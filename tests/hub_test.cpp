// Both hubs against a simulated main board, with the ESPHome parts they use from tests/stubs:
//   g++ -std=c++20 -Wall -Wextra -Werror -Itests/stubs -o hub_test tests/hub_test.cpp
//     components/jebao/jebao_serial.cpp components/jebao/gizwits.cpp && ./hub_test
// Late statuses, lost acks, failed writes, a lost link, link resets and the clock.
#include <cstdio>
#include <functional>
#include <vector>

#include "../components/jebao/gizwits.h"
#include "../components/jebao/jebao_serial.h"

namespace esphome::jebao {

static int failures = 0;

static void check(bool ok, const char *what) {
  if (!ok) {
    std::printf("FAIL: %s\n", what);
    failures++;
  }
}

using Bytes = std::vector<uint8_t>;
static constexpr uint32_t STEP_MS = 10;

// ---------------------------------------------------------------- pump

/// MDP main board: power, feed, speed, feed time, error, program flag, auto mode, auto gears, unused.
struct PumpBoard {
  uart::UARTComponent uart;
  JebaoSerial hub;
  Bytes fields{1, 0, 66, 5, 0, 0, 1, 66, 0};
  std::vector<Bytes> sets;
  bool answers{true};
  bool acks{true};
  /// Set frames to lose
  int lose{0};
  bool applies{true};

  PumpBoard() {
    this->hub.set_uart_parent(&this->uart);
    this->hub.set_layout(8, 5, 6);
  }
  void send(const Bytes &data) {
    Bytes frame{0xF5, 0x0A, static_cast<uint8_t>(data.size() + 2)};
    uint8_t sum = frame[2];
    for (uint8_t byte : data) {
      frame.push_back(byte);
      sum += byte;
    }
    frame.push_back(sum);
    this->uart.rx.insert(this->uart.rx.end(), frame.begin(), frame.end());
  }
  void status() {
    Bytes data{0x01};
    data.insert(data.end(), this->fields.begin(), this->fields.end());
    this->send(data);
  }
  void step() {
    stub::now += STEP_MS;
    this->hub.loop();
    const Bytes tx = std::move(this->uart.tx);
    this->uart.tx.clear();
    for (size_t i = 0; i + 3 < tx.size(); i += 2u + tx[i + 2]) {
      const uint8_t *data = &tx[i + 3];
      if (data[0] == 0x02) {
        this->sets.emplace_back(data, data + tx[i + 2] - 2);
        if (this->lose > 0) {
          this->lose--;
          continue;
        }
        if (!this->answers)
          continue;
        if (this->applies) {
          for (size_t n = 0; n < 4; n++)
            this->fields[n] = data[1 + n];
          for (size_t n = 5; n < 8; n++)
            this->fields[n] = data[n];
        }
        if (this->acks)
          this->send({0x02, 0x00});
      } else if (data[0] == 0x01 && this->answers) {
        this->status();
      }
    }
  }
  void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i += STEP_MS)
      this->step();
  }
};

static void test_pump_changes() {
  PumpBoard board;
  board.run(3000);
  check(board.hub.has_status(), "pump status");
  board.hub.set_field(3, 80);
  board.run(3000);
  check(board.fields[2] == 80 && board.sets.size() == 1, "pump change sent once");

  // an old status between two changes does not bring the first value back
  board.answers = false;
  board.hub.set_field(3, 70);
  board.step();
  board.status();
  board.step();
  board.hub.set_field(4, 9);
  board.step();
  check(board.sets.back()[3] == 70 && board.sets.back()[4] == 9, "second change keeps the first");
  board.answers = true;
  board.run(5000);
  check(board.fields[2] == 70 && board.fields[3] == 9, "both changes on the pump");
}

static void test_pump_lost_off() {
  // the ack of ON must not count for the OFF that got lost
  PumpBoard board;
  board.fields[0] = 0;
  board.run(3000);
  board.hub.set_field(1, 1);
  board.step();
  board.lose = 1;
  board.hub.set_field(1, 0);
  board.run(6000);
  check(board.fields[0] == 0 && board.sets.size() == 3 && board.sets.back()[1] == 0, "lost switch-off is sent again");
}

static void test_pump_no_answer() {
  // off taken, acks and statuses lost: the next change does not bring the old on back
  PumpBoard board;
  board.run(3000);
  board.acks = false;
  board.answers = false;
  board.fields[0] = 0;
  board.hub.set_field(1, 0);
  board.run(3500);
  board.sets.clear();
  board.hub.set_field(3, 80);
  check(board.uart.tx.empty(), "no set frame after unanswered ones");
  board.run(100);
  check(board.sets.empty(), "nor later");
  board.acks = true;
  board.answers = true;
  board.run(3000);
  board.hub.set_field(3, 80);
  board.run(3000);
  check(board.fields[0] == 0 && board.fields[2] == 80, "changes go on from the new status");
}

static void test_pump_refused() {
  PumpBoard board;
  board.applies = false;
  board.run(3000);
  board.hub.set_field(3, 90);
  board.run(20000);
  check(board.sets.size() == 3, "a value the pump refuses is sent 3 times");
  board.applies = true;
  board.hub.set_field(4, 7);
  board.run(3000);
  check(board.fields[2] == 66 && board.fields[3] == 7, "a dropped value does not go out later");
}

static void test_pump_stale() {
  PumpBoard board;
  board.hub.set_mcu_watchdog(6);
  board.hub.set_mcu_watchdog_reset(500);
  board.run(3000);
  board.answers = false;
  board.run(7500);
  board.hub.set_field(3, 90);
  board.run(100);
  check(board.sets.empty(), "no set frame from an old status");
  // through the link resets, up to the reboot after the third
  const int reboots = stub::reboots;
  bool in_break = false;
  for (int i = 0; i < 4000 && stub::reboots == reboots; i++) {
    board.step();
    if (board.uart.tx_break) {
      in_break = true;
      board.send({0x05, 0x01});
    }
    board.hub.set_field(3, 90);
  }
  check(in_break && board.uart.sent_in_break == 0, "nothing sent while TX is low");
  check(board.sets.empty(), "no set frame after a link reset without a status");
  check(stub::reboots > reboots, "reboot after three resets");
  board.answers = true;
  board.run(3000);
  board.hub.set_field(3, 90);
  board.run(3000);
  check(board.fields[2] == 90, "changes work again after a status");
}

static void test_pump_layout() {
  PumpBoard board;
  board.fields[8] = 1;
  board.run(3000);
  board.hub.set_field(3, 90);
  board.run(3000);
  check(board.hub.has_status() && board.sets.empty(), "a status with more fields blocks changes");
}

struct FakeProgram : ProgramOwner {
  void apply_program(StatusBlock &image) override {
    image[6] = this->flag;
    image[8] = 42;
  }
  uint8_t flag{1};
};

static void test_pump_program() {
  PumpBoard board;
  FakeProgram program;
  board.hub.set_program(&program);
  board.run(3000);
  board.lose = 1;
  board.hub.update_program();
  board.run(3000);
  check(board.fields[5] == 1 && board.fields[7] == 42, "program fields sent, again without an ack");
  // the program fields come from the program at send time, not from an older set
  board.lose = 1;
  board.hub.update_program();
  board.step();
  program.flag = 0;
  board.run(3000);
  check(board.fields[5] == 0, "resend carries the current program");
}

// ---------------------------------------------------------------- gizwits

static const char *const KEY = "1aa33c38ba9d4b78a9e7796705b2fad7";
static constexpr size_t STATUS = 792;
static constexpr size_t WRITABLE = 789;

struct GizwitsBoard {
  uart::UARTComponent uart;
  JebaoGizwits hub;
  time::RealTimeClock clock;
  Bytes status = Bytes(STATUS, 0);
  GizwitsDecoder decoder{1100};
  struct Write {
    uint8_t sn;
    uint64_t flags;
    Bytes area;
  };
  std::vector<Write> writes;
  int infos{0};
  int reads{0};
  uint8_t sn{0};
  bool answers{true};
  bool takes_writes{true};
  /// Writes are acked but not taken / taken but not acked
  bool applies{true};
  bool acks{true};
  /// The status the hub shows
  Bytes shown;
  /// Answers to the status read that are cut short
  int short_reads{0};
  bool reports{true};

  explicit GizwitsBoard(const char *key = KEY) : key(key) {
    this->hub.set_uart_parent(&this->uart);
    this->hub.set_product_key(KEY);
    this->hub.set_layout(STATUS, WRITABLE, 3, 39);
    this->hub.set_clock(37, 781, 38, 785);
    this->hub.set_time_id(&this->clock);
    this->hub.add_on_status_callback([this](const GizwitsStatus &status) { this->shown = status; });
    this->hub.setup();
  }
  void send(uint8_t cmd, uint8_t sn, const Bytes &payload) {
    Bytes wire;
    gizwits_encode(cmd, sn, payload.data(), payload.size(), wire);
    this->uart.rx.insert(this->uart.rx.end(), wire.begin(), wire.end());
  }
  void report() {
    Bytes payload{0x04};
    payload.insert(payload.end(), this->status.begin(), this->status.end());
    this->send(0x05, ++this->sn, payload);
  }
  void take(const Write &write) {
    const Bytes &area = write.area;
    auto copy = [this, &area](size_t from, size_t len) {
      for (size_t i = from; i < from + len; i++)
        this->status[i] = area[i];
    };
    for (uint8_t attr = 0; attr < 39; attr++) {
      if ((write.flags >> attr & 1) == 0)
        continue;
      if (attr <= 17) {
        const uint8_t mask = 1 << (attr % 8);
        uint8_t &byte = this->status[2 - attr / 8];
        byte = (byte & ~mask) | (area[2 - attr / 8] & mask);
      } else if (attr >= 29 && attr <= 36) {
        copy(13 + 96 * (attr - 29), 96);
      } else if (attr == 37) {
        copy(781, 4);
      } else if (attr == 38) {
        copy(785, 4);
      } else if (attr >= 20 && attr <= 27) {
        copy(4 + attr - 20, 1);
      }
    }
  }
  void handle(uint8_t cmd, uint8_t sn, const uint8_t *payload, size_t len) {
    if (cmd == 0x03 && len > 0 && payload[0] == 0x01) {
      Write write{sn, 0, Bytes(payload + 6, payload + len)};
      for (int i = 0; i < 5; i++)
        write.flags = write.flags << 8 | payload[1 + i];
      this->writes.push_back(write);
      if (!this->answers || !this->takes_writes)
        return;
      if (this->applies)
        this->take(write);
      if (this->acks)
        this->send(0x04, sn, {});
      if (this->reports)
        this->report();
      return;
    }
    if (cmd == 0x01)
      this->infos++;
    if (cmd == 0x03)
      this->reads++;
    if (!this->answers)
      return;
    if (cmd == 0x01) {
      Bytes info(74, '0');
      for (size_t i = 0; i < 32; i++)
        info[32 + i] = this->key[i];
      this->send(0x02, sn, info);
    } else if (cmd == 0x03) {
      Bytes reply{0x03};
      if (this->short_reads > 0) {
        this->short_reads--;
      } else {
        reply.insert(reply.end(), this->status.begin(), this->status.end());
      }
      this->send(0x04, sn, reply);
    } else if (cmd == 0x07 || cmd == 0x0D) {
      this->send(cmd + 1, sn, {});
    }
  }
  void step() {
    stub::now += STEP_MS;
    this->hub.loop();
    const Bytes tx = std::move(this->uart.tx);
    this->uart.tx.clear();
    for (uint8_t byte : tx) {
      if (this->decoder.feed(byte) == GizwitsDecoder::FRAME)
        this->handle(this->decoder.cmd(), this->decoder.sn(), this->decoder.payload(), this->decoder.payload_size());
    }
  }
  void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i += STEP_MS)
      this->step();
  }
  void run_until(const std::function<bool()> &done, uint32_t ms) {
    for (uint32_t i = 0; i < ms && !done(); i += STEP_MS)
      this->step();
  }
  /// Slot of the first head
  void set_ml(uint8_t slot, uint16_t ml) {
    const uint8_t data[] = {static_cast<uint8_t>(ml >> 8), static_cast<uint8_t>(ml)};
    this->hub.write_bytes(29, 13 + slot * 4 + 2, data, 2);
  }
  uint16_t ml(uint8_t slot) const { return this->status[13 + slot * 4 + 2] << 8 | this->status[13 + slot * 4 + 3]; }
  bool manual(uint8_t head) const { return (this->status[2] >> head & 1) != 0; }

  const char *key;
};

static void test_gizwits_slots() {
  GizwitsBoard board;
  board.status[13 + 3] = 100;
  board.run(1000);
  check(!board.shown.empty(), "gizwits status");

  // two slots of one schedule, with an old status in between
  board.answers = false;
  board.set_ml(0, 3);
  board.step();
  board.report();
  board.set_ml(1, 7);
  board.answers = true;
  board.run(3000);
  check(board.ml(0) == 3 && board.ml(1) == 7, "an old status does not undo a slot");

  // four quick edits, then the area carries them all
  for (uint8_t slot = 0; slot < 4; slot++)
    board.set_ml(slot, 20 + slot);
  board.run(3000);
  check(board.ml(0) == 20 && board.ml(1) == 21 && board.ml(2) == 22 && board.ml(3) == 23, "four quick edits");

  // no report after the ack: the next edit still carries the first one
  board.reports = false;
  board.set_ml(0, 30);
  board.run(500);
  board.set_ml(1, 31);
  board.run(500);
  check(board.ml(0) == 30 && board.ml(1) == 31, "an acked slot is kept until a status shows it");
}

static void test_gizwits_failed_write() {
  GizwitsBoard board;
  board.run(1000);
  board.takes_writes = false;
  board.set_ml(0, 500);
  board.run(3000);
  check(board.writes.size() == 3, "a write is sent 3 times");
  board.takes_writes = true;
  board.set_ml(1, 5);
  board.run(3000);
  check(board.ml(0) == 0 && board.ml(1) == 5, "a failed write does not go out with the next one");
}

static void test_gizwits_off() {
  GizwitsBoard board;
  board.run(1000);
  board.hub.write_bits(1, 1, 1, 1);
  board.run(500);
  check(board.manual(1), "manual run on");

  // off goes ahead of the edits in the queue
  for (uint8_t attr = 20; attr < 28; attr++)
    board.hub.write_value(attr, 4 + attr - 20, 2);
  board.hub.write_bits(1, 1, 1, 0);
  board.writes.clear();
  board.run(3000);
  check(!board.manual(1) && board.writes[0].flags == 1u << 1, "switch-off first");
  check(board.status[11] == 2, "the other edits follow");

  // off while the link is down: sent after the handshake; an edit and a start are dropped
  board.hub.write_bits(1, 1, 1, 1);
  board.run(500);
  board.answers = false;
  const int infos = board.infos;
  board.run_until([&] { return board.infos > infos; }, 200000);
  board.hub.write_bits(1, 1, 1, 0);
  board.hub.write_bits(2, 2, 1, 1);
  board.set_ml(0, 9);
  board.writes.clear();
  board.run(20000);
  check(board.writes.empty() && board.manual(1), "nothing written without a link");
  board.answers = true;
  board.run(15000);
  check(!board.manual(1) && !board.manual(2) && board.ml(0) == 0,
        "only the switch-off goes out after the link is back");
}

static void test_gizwits_quick_toggle() {
  // on, its ack lost, then off: the resend of on is given up
  GizwitsBoard board;
  board.run(1000);
  board.acks = false;
  board.hub.write_bits(1, 1, 1, 1);
  board.step();
  check(board.manual(1), "on taken, ack lost");
  board.hub.write_bits(1, 1, 1, 0);
  board.acks = true;
  board.writes.clear();
  board.run(3000);
  check(!board.manual(1) && board.writes.size() == 1 && (board.writes[0].area[2] & 2) == 0, "off replaces on");
}

static void test_gizwits_stop_not_taken() {
  // an acked switch-off the board did not take is sent again, also when the link goes down in between
  GizwitsBoard board;
  board.run(1000);
  board.hub.write_bits(1, 1, 1, 1);
  board.run(500);
  board.applies = false;
  board.hub.write_bits(1, 1, 1, 0);
  board.run(500);
  check(board.manual(1), "switch-off acked, not taken");
  board.applies = true;
  board.run(15000);
  check(!board.manual(1), "switch-off sent again");

  board.hub.write_bits(1, 1, 1, 1);
  board.run(50000);
  board.applies = false;
  board.hub.write_bits(1, 1, 1, 0);
  board.run(300);
  board.answers = false;
  const int infos = board.infos;
  board.run_until([&] { return board.infos > infos; }, 200000);
  check(board.infos > infos && board.manual(1), "link lost with a switch-off open");
  board.applies = true;
  board.answers = true;
  board.run(15000);
  check(!board.manual(1), "switch-off sent after the link is back");
}

static void test_gizwits_old_status() {
  // on taken, its report lost; off acked, not taken: the old status shows off, but does not confirm it
  GizwitsBoard board;
  board.run(1000);
  board.reports = false;
  board.hub.write_bits(1, 1, 1, 1);
  board.run(500);
  board.applies = false;
  board.hub.write_bits(1, 1, 1, 0);
  board.run(500);
  check(board.manual(1), "off acked, not taken, no report");
  board.applies = true;
  board.run(15000);
  check(!board.manual(1), "off sent again after a status read");

  // off when it is off already: no report, one read, no resend
  board.report();
  board.run(100);
  board.writes.clear();
  const int reads = board.reads;
  board.hub.write_bits(1, 1, 1, 0);
  board.run(30000);
  check(board.writes.size() == 1 && board.reads == reads + 1, "a needless off is written once");
}

static void test_gizwits_start_once() {
  // on taken, its ack lost, stopped at the device: the start is not sent again
  GizwitsBoard board;
  board.run(1000);
  board.acks = false;
  board.hub.write_bits(1, 1, 1, 1);
  board.run(50);
  check(board.manual(1) && board.writes.size() == 1, "start taken, ack lost");
  board.status[2] = 0;
  board.report();
  board.acks = true;
  board.run(5000);
  check(!board.manual(1) && board.writes.size() == 1, "no second start");
}

static void test_gizwits_repeated_report() {
  // a report that comes again after a write is older than the write
  GizwitsBoard board;
  board.run(1000);
  board.report();
  board.run(20);
  Bytes old{0x04};
  old.insert(old.end(), board.status.begin(), board.status.end());
  board.reports = false;
  board.status[13 + 3] = 9;
  board.hub.write_bits(1, 1, 1, 1);
  board.hub.write_bits(1, 1, 1, 0);
  board.applies = false;
  board.status[2] = 2;
  board.run(100);
  board.send(0x05, board.sn, old);
  board.applies = true;
  board.run(15000);
  check(!board.manual(1), "a repeated report does not confirm a switch-off");
  check(board.shown[13 + 3] == 9, "nor replace a newer status");
}

static void test_gizwits_two_stops() {
  // a switch-off without an ack does not hold up the next one
  GizwitsBoard board;
  board.run(1000);
  board.hub.write_bits(1, 1, 1, 1);
  board.hub.write_bits(2, 2, 1, 1);
  board.run(1000);
  board.takes_writes = false;
  board.hub.write_bits(1, 1, 1, 0);
  board.hub.write_bits(2, 2, 1, 0);
  board.writes.clear();
  board.run_until([&] { return board.writes.size() == 4; }, 10000);
  check(board.writes.size() == 4 && board.writes[2].flags == 1u << 1 && board.writes[3].flags == 1u << 2,
        "switch-offs take turns");
}

static void test_gizwits_late_start() {
  // the board is silent, not yet missed: a start that waits is dropped, the switch-off is not
  GizwitsBoard board;
  board.run(1000);
  board.hub.write_bits(1, 1, 1, 1);
  board.run(500);
  board.answers = false;
  board.hub.write_bits(1, 1, 1, 0);
  board.hub.write_bits(2, 2, 1, 1);
  board.run(20000);
  board.answers = true;
  board.run(20000);
  check(!board.manual(1) && !board.manual(2), "no late start");
}

static void test_gizwits_retry_base() {
  // the ack is lost and the schedule changes before the resend: the resend carries the new schedule
  GizwitsBoard board;
  board.run(1000);
  board.takes_writes = false;
  board.set_ml(0, 5);
  board.step();
  board.status[13 + 4 + 3] = 50;
  board.report();
  board.step();
  board.takes_writes = true;
  board.run(3000);
  check(board.ml(0) == 5 && board.ml(1) == 50, "a resend uses the latest status");

  // taken and acked, the report lost: the next write starts from a new status
  board.status[13 + 3] = 100;
  board.report();
  board.run(100);
  board.reports = false;
  board.set_ml(0, 0);
  board.run(12000);
  board.set_ml(1, 60);
  board.run(1000);
  check(board.ml(0) == 0 && board.ml(1) == 60, "a slot set to 0 stays 0");
}

static void test_gizwits_early_stop() {
  // a switch-off before the first status is kept, an edit is not; no reboot while it waits
  GizwitsBoard board;
  board.status[2] = 2;
  board.answers = false;
  board.run(100);
  board.hub.write_bits(1, 1, 1, 0);
  board.set_ml(0, 5);
  board.run(20000);
  board.answers = true;
  board.run(10000);
  check(!board.manual(1) && board.ml(0) == 0, "early switch-off sent");

  board.hub.set_mcu_watchdog(6);
  board.answers = false;
  board.hub.write_bits(1, 1, 1, 0);
  const int reboots = stub::reboots;
  board.run(250000);
  check(stub::reboots == reboots, "no reboot while a switch-off waits");
  board.run(100000);
  check(stub::reboots > reboots, "reboot once it is given up");
}

static void test_gizwits_handshake() {
  GizwitsBoard board;
  // a status before the handshake is shown, not written from
  board.answers = false;
  board.report();
  board.run(100);
  board.set_ml(0, 5);
  board.answers = true;
  board.short_reads = 1;
  board.run(6000);
  check(board.reads == 2, "a short status is asked for again");
  check(board.writes.empty(), "no write before the handshake");
  board.set_ml(0, 5);
  board.run(1000);
  check(board.ml(0) == 5, "write after the handshake");

  // the link comes back with other settings: they are the new base
  board.answers = false;
  const int infos = board.infos;
  board.run_until([&] { return board.infos > infos; }, 200000);
  board.status[13 + 3] = 77;
  board.answers = true;
  board.run(15000);
  board.set_ml(1, 6);
  board.run(1000);
  check(board.ml(0) == 77 && board.ml(1) == 6, "writes use the status of the new link");
}

static void test_gizwits_other_key() {
  GizwitsBoard board("5ab6019f2dbb4ae7a42b48d2b8ce0530");
  board.run(1000);
  board.set_ml(0, 5);
  board.hub.write_bits(1, 1, 1, 0);
  board.run(3000);
  check(!board.shown.empty() && board.writes.empty(), "another product key blocks writes");
}

static void test_gizwits_clock() {
  GizwitsBoard board;
  board.hub.sync_clock();
  board.run(2000);
  check(board.writes.empty(), "no clock without a valid time");
  board.clock.value = {40, 33, 16, 28, 12, 2026, 1798475620};
  board.run(500);
  check(board.writes.size() == 1 && board.writes[0].flags == 3ull << 37, "clock written once");
  check(board.status[781] == 20 && board.status[782] == 26 && board.status[783] == 12 && board.status[784] == 28 &&
            board.status[786] == 16 && board.status[787] == 33 && board.status[788] == 40,
        "clock value");
  // a failed clock write is made again, with the time of then
  board.takes_writes = false;
  board.hub.sync_clock();
  board.run(3000);
  board.takes_writes = true;
  board.clock.value.minute = 35;
  board.writes.clear();
  board.run(70000);
  check(board.writes.size() == 1 && board.status[787] == 35, "clock write repeated");
}

static void test_gizwits_watchdog() {
  GizwitsBoard board;
  board.hub.set_mcu_watchdog(6);
  board.hub.set_mcu_watchdog_reset(500);
  board.run(1000);
  board.answers = false;
  const int reboots = stub::reboots;
  board.run_until([&] { return board.uart.tx_break; }, 200000);
  check(board.uart.tx_break, "TX break without answers");
  board.report();
  board.run(300);
  check(board.uart.sent_in_break == 0, "no ack while TX is low");
  board.answers = true;
  board.run(15000);
  board.set_ml(0, 5);
  board.run(1000);
  check(board.ml(0) == 5 && stub::reboots == reboots, "works after the reset");
}

static void test_gizwits_cut_frame() {
  GizwitsBoard board;
  board.run(1000);
  // half a status, silence, then a whole one
  board.status[4] = 3;
  Bytes payload{0x04};
  payload.insert(payload.end(), board.status.begin(), board.status.end());
  Bytes wire;
  gizwits_encode(0x05, 0x70, payload.data(), payload.size(), wire);
  board.uart.rx.insert(board.uart.rx.end(), wire.begin(), wire.begin() + 400);
  board.run(500);
  check(board.shown[4] == 0, "half a frame is not used");
  board.report();
  board.run(100);
  check(board.shown[4] == 3, "the frame after it is");
}

}  // namespace esphome::jebao

int main() {
  using namespace esphome::jebao;
  test_pump_changes();
  test_pump_lost_off();
  test_pump_no_answer();
  test_pump_refused();
  test_pump_stale();
  test_pump_layout();
  test_pump_program();
  test_gizwits_slots();
  test_gizwits_failed_write();
  test_gizwits_off();
  test_gizwits_quick_toggle();
  test_gizwits_stop_not_taken();
  test_gizwits_old_status();
  test_gizwits_start_once();
  test_gizwits_repeated_report();
  test_gizwits_two_stops();
  test_gizwits_late_start();
  test_gizwits_retry_base();
  test_gizwits_early_stop();
  test_gizwits_handshake();
  test_gizwits_other_key();
  test_gizwits_clock();
  test_gizwits_watchdog();
  test_gizwits_cut_frame();
  if (failures != 0)
    return 1;
  std::printf("hub_test passed\n");
  return 0;
}

// Gizwits serial protocol check for the MD-4 doser, without ESPHome:
//   g++ -std=c++17 -Wall -Wextra -Werror -o gizwits_frame_test tests/gizwits_frame_test.cpp && ./gizwits_frame_test
// Frames of the stock firmware, stuffing, bad frames, replies, write flags and the Wi-Fi status word.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../components/jebao/gizwits_frame.h"

namespace esphome::jebao {

static int failures = 0;

static void check(bool ok, const char *what) {
  if (!ok) {
    std::printf("FAIL: %s\n", what);
    failures++;
  }
}

using Bytes = std::vector<uint8_t>;

static Bytes encode(uint8_t cmd, uint8_t sn, const Bytes &payload) {
  Bytes out;
  gizwits_encode(cmd, sn, payload.data(), payload.size(), out);
  return out;
}

struct Seen {
  int frames{0};
  int bad_checksums{0};
  int bad_lengths{0};
  uint8_t cmd{0};
  uint8_t sn{0};
  Bytes payload;
};

static Seen decode(GizwitsDecoder &decoder, const Bytes &wire) {
  Seen seen;
  for (uint8_t byte : wire) {
    switch (decoder.feed(byte)) {
      case GizwitsDecoder::FRAME:
        seen.frames++;
        seen.cmd = decoder.cmd();
        seen.sn = decoder.sn();
        seen.payload.assign(decoder.payload(), decoder.payload() + decoder.payload_size());
        break;
      case GizwitsDecoder::BAD_CHECKSUM:
        seen.bad_checksums++;
        seen.cmd = decoder.cmd();
        seen.sn = decoder.sn();
        break;
      case GizwitsDecoder::BAD_LENGTH:
        seen.bad_lengths++;
        break;
      default:
        break;
    }
  }
  return seen;
}

static void test_fixed_frames() {
  // heartbeat, sn 5: no payload
  check(encode(0x07, 0x05, {}) == Bytes({0xFF, 0xFF, 0x00, 0x05, 0x07, 0x05, 0x00, 0x00, 0x11}), "heartbeat frame");
  // Wi-Fi status 0x253A as the stock firmware sent it online: two bytes, high first
  check(encode(0x0D, 0x02, {0x25, 0x3A}) == Bytes({0xFF, 0xFF, 0x00, 0x07, 0x0D, 0x02, 0x00, 0x00, 0x25, 0x3A, 0x75}),
        "Wi-Fi status frame");
  // status report of the MCU: FF FF 03 1E 05 sn 00 00 04 + 792 bytes
  Bytes report(793, 0x00);
  report[0] = 0x04;
  const Bytes wire = encode(0x05, 0x09, report);
  check(wire.size() == 802 && wire[2] == 0x03 && wire[3] == 0x1E && wire[4] == 0x05 && wire[8] == 0x04,
        "status report header");
  // network time reply of the stock firmware: 2026-12-09 16:33:40 local, epoch 0x6B1966C4
  const Bytes time = {0x07, 0xEA, 0x0C, 0x09, 0x10, 0x21, 0x28, 0x6B, 0x19, 0x66, 0xC4};
  GizwitsDecoder decoder(1100);
  const Seen seen = decode(decoder, encode(0x18, 0x21, time));
  check(seen.frames == 1 && seen.cmd == 0x18 && seen.sn == 0x21 && seen.payload == time, "time reply round trip");
}

static void test_stuffing() {
  // FF in the payload and in the sn: each followed by 55, the length counts neither
  const Bytes wire = encode(0x03, 0xFF, {0xFF, 0x01, 0xFF});
  check(wire == Bytes({0xFF, 0xFF, 0x00, 0x08, 0x03, 0xFF, 0x55, 0x00, 0x00, 0xFF, 0x55, 0x01, 0xFF, 0x55, 0x09}),
        "stuffed frame");
  GizwitsDecoder decoder(1100);
  Seen seen = decode(decoder, wire);
  check(seen.frames == 1 && seen.sn == 0xFF && seen.payload == Bytes({0xFF, 0x01, 0xFF}), "stuffed frame decoded");
  // a checksum of FF is stuffed too: 00 05 07 F3 00 00 -> sum FF
  const Bytes sum_ff = encode(0x07, 0xF3, {});
  check(sum_ff == Bytes({0xFF, 0xFF, 0x00, 0x05, 0x07, 0xF3, 0x00, 0x00, 0xFF, 0x55}), "stuffed checksum");
  seen = decode(decoder, sum_ff);
  check(seen.frames == 1 && seen.sn == 0xF3, "stuffed checksum decoded");
  // the next frame follows at once
  seen = decode(decoder, encode(0x08, 0x01, {}));
  check(seen.frames == 1 && seen.cmd == 0x08, "frame after a stuffed checksum");
}

static void test_bad_frames() {
  GizwitsDecoder decoder(1100);
  Bytes wire = encode(0x05, 0x07, {0x04, 0x01, 0x02});
  wire.back() ^= 0x01;
  Seen seen = decode(decoder, wire);
  check(seen.frames == 0 && seen.bad_checksums == 1 && seen.cmd == 0x05 && seen.sn == 0x07, "bad checksum");
  // length below a frame without payload, and above the limit
  seen = decode(decoder, {0xFF, 0xFF, 0x00, 0x04, 0x07});
  check(seen.frames == 0 && seen.bad_lengths == 1, "short length");
  seen = decode(decoder, {0xFF, 0xFF, 0x7F, 0x00});
  check(seen.frames == 0 && seen.bad_lengths == 1, "long length");
  // a frame cut off is dropped by the next header, also when it ends in an FF without its 55
  const Bytes ack = encode(0x08, 0x04, {});
  for (const Bytes &cut :
       {Bytes{0xFF, 0xFF, 0x03, 0x1E, 0x05, 0x01, 0x00}, Bytes{0xFF, 0xFF, 0x03, 0x1E, 0x05, 0xFF}}) {
    Bytes both = cut;
    both.insert(both.end(), ack.begin(), ack.end());
    seen = decode(decoder, both);
    check(seen.frames == 1 && seen.bad_checksums == 0 && seen.cmd == 0x08 && seen.sn == 0x04, "frame after a cut one");
  }
  // noise and extra header bytes before a frame
  Bytes noisy = {0x00, 0x12, 0xFF, 0x34, 0xFF, 0xFF, 0xFF};
  const Bytes heartbeat = encode(0x08, 0x03, {});
  noisy.insert(noisy.end(), heartbeat.begin() + 2, heartbeat.end());
  seen = decode(decoder, noisy);
  check(seen.frames == 1 && seen.cmd == 0x08 && seen.sn == 0x03, "noise before a frame");
  // split over two reads
  const Bytes report = encode(0x05, 0x10, {0x04, 0xAA, 0xBB});
  seen = decode(decoder, Bytes(report.begin(), report.begin() + 6));
  check(seen.frames == 0, "first half");
  seen = decode(decoder, Bytes(report.begin() + 6, report.end()));
  check(seen.frames == 1 && seen.payload == Bytes({0x04, 0xAA, 0xBB}), "second half");
}

static void test_replies() {
  // Wi-Fi status 0D sn 7 is acked by 0E sn 7 only
  check(gizwits_is_reply(0x0E, 0x07, 0x0D, 0x07), "ack");
  check(!gizwits_is_reply(0x0E, 0x08, 0x0D, 0x07), "ack with another sn");
  check(!gizwits_is_reply(0x08, 0x07, 0x0D, 0x07), "reply to another command");
  check(!gizwits_is_reply(0x0D, 0x07, 0x0D, 0x07), "echo of the request");
  check(!gizwits_is_reply(0x06, 0x07, 0x0D, 0x07), "status ack is not a Wi-Fi ack");
}

static void test_write_flags() {
  // the app's Set Time: YMDData (37) + HMSData (38) = 60 00 00 00 00
  uint8_t flags[5] = {};
  gizwits_set_flag(flags, sizeof(flags), 37);
  gizwits_set_flag(flags, sizeof(flags), 38);
  check(flags[0] == 0x60 && flags[1] == 0 && flags[2] == 0 && flags[3] == 0 && flags[4] == 0, "clock flags");
  uint8_t power[5] = {};
  gizwits_set_flag(power, sizeof(power), 0);
  check(power[4] == 0x01 && power[0] == 0, "power flag");
  uint8_t outside[5] = {};
  gizwits_set_flag(outside, sizeof(outside), 40);
  check(outside[0] == 0 && outside[4] == 0, "flag outside the mask");
}

static void test_wifi_status() {
  // RSSI levels of the stock module
  const struct {
    int dbm;
    uint8_t level;
  } levels[] = {{-120, 0}, {-100, 0}, {-99, 1}, {-81, 1}, {-80, 2}, {-76, 2}, {-75, 3}, {-71, 3}, {-70, 4},
                {-66, 4},  {-65, 5},  {-61, 5}, {-60, 6}, {-56, 6}, {-55, 7}, {-28, 7}, {0, 7}};
  for (const auto &row : levels)
    check(gizwits_rssi_level(row.dbm) == row.level, "RSSI level");
  // offline: no cloud and no client, the router bit stays
  check(gizwits_wifi_status(false, 0) == 0x0012, "no Wi-Fi");
  check(gizwits_wifi_status(false, 5) == 0x0512, "Wi-Fi, no client");
  check(gizwits_wifi_status(true, 5) == 0x0D32, "client connected");
  check(gizwits_wifi_status(true, 9) == 0x0932, "level limited to 3 bits");
  // 0x253A of the stock module online = this word at level 5 plus binding (3) and BLE service (13), without client (11)
  check(((gizwits_wifi_status(true, 5) & ~GIZWITS_WIFI_CLIENT) | 0x2008) == 0x253A, "stock online word");
  // retry timing of the stock module: 300 ms plus the frame time
  check(gizwits_reply_timeout_ms(11) == 300 && gizwits_reply_timeout_ms(807) == 356, "reply timeout");
}

static void test_names() {
  const uint8_t write[] = {0x01};
  const uint8_t read[] = {0x02};
  const uint8_t status[] = {0x03};
  check(std::strcmp(gizwits_command_name(0x07, nullptr, 0), "heartbeat") == 0, "heartbeat name");
  check(std::strcmp(gizwits_command_name(0x03, write, 1), "write request") == 0, "write request name");
  check(std::strcmp(gizwits_command_name(0x03, read, 1), "status request") == 0, "status request name");
  check(std::strcmp(gizwits_command_name(0x04, status, 1), "status ack") == 0, "status ack name");
  check(std::strcmp(gizwits_command_name(0x04, nullptr, 0), "write ack") == 0, "write ack name");
  check(std::strcmp(gizwits_command_name(0x0E, nullptr, 0), "Wi-Fi status report ack") == 0, "Wi-Fi ack name");
  check(std::strcmp(gizwits_command_name(0x05, status, 1), "p0 report") == 0, "p0 report name");
  check(std::strcmp(gizwits_command_name(0x29, nullptr, 0), "module reboot request") == 0, "module reboot name");
  check(std::strcmp(gizwits_command_name(0x21, nullptr, 0), "module info request") == 0, "module info name");
  check(std::strcmp(gizwits_command_name(0x1E, nullptr, 0), "OTA data ack") == 0, "OTA data ack name");
  check(std::strcmp(gizwits_command_name(0x55, nullptr, 0), "unknown") == 0, "unknown name");
}

static void test_random() {
  std::srand(20261223);
  GizwitsDecoder decoder(1100);
  for (int round = 0; round < 20000; round++) {
    Bytes payload(std::rand() % 40);
    for (auto &byte : payload)
      byte = std::rand() % 4 == 0 ? 0xFF : std::rand();
    const uint8_t cmd = std::rand();
    const uint8_t sn = std::rand();
    const Seen seen = decode(decoder, encode(cmd, sn, payload));
    if (seen.frames != 1 || seen.cmd != cmd || seen.sn != sn || seen.payload != payload) {
      check(false, "random round trip");
      return;
    }
  }
}

}  // namespace esphome::jebao

int main() {
  using namespace esphome::jebao;
  test_fixed_frames();
  test_stuffing();
  test_bad_frames();
  test_replies();
  test_write_flags();
  test_wifi_status();
  test_names();
  test_random();
  if (failures != 0)
    return 1;
  std::printf("gizwits_frame_test passed\n");
  return 0;
}

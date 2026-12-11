// Set frame check for the F5 0A link, without ESPHome:
//   g++ -std=c++17 -Wall -Wextra -Werror -o frame_test tests/frame_test.cpp && ./frame_test
// Fixed frames for the MOW and MDP layouts, then random layouts, statuses and changes against the first
// implementation, which wrote the changes straight into the set frame.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../components/jebao/frame.h"

namespace esphome::jebao {

struct Change {
  uint8_t field;
  uint8_t value;
};

// status_fields, error_field, program_field of the examples; the MOW has its program field only with the
// program package
static constexpr Layout MOW{14, 8, 10};
static constexpr Layout MOW_PLAIN{14, 8, 0};
static constexpr Layout MDP{8, 5, 6};

static size_t new_frame(StatusBlock image, const Layout &layout, bool program, const Change *changes, size_t count,
                        SetFrame &out) {
  for (size_t i = 0; i < count; i++)
    set_image_field(image, layout, changes[i].field, changes[i].value);
  if (!program)
    clear_program_flag(image, layout);
  return build_set_frame(image, layout, out);
}

static size_t first_frame(const StatusBlock &status, const Layout &layout, bool program, const Change *changes,
                          size_t count, SetFrame &out) {
  const uint8_t err = layout.error_field;
  const size_t last_field = layout.fields;
  out[0] = 0x02;
  size_t n = 1;
  for (size_t field = 1; field <= last_field; field++) {
    if (field != err)
      out[n++] = status[field];
  }
  out[n++] = 0x00;
  for (size_t i = 0; i < count; i++) {
    const auto &change = changes[i];
    if (change.field == 0 || change.field == err || change.field > last_field)
      continue;
    out[err != 0 && change.field > err ? change.field - 1 : change.field] = change.value;
  }
  if (!program && layout.program_field != 0)
    out[err != 0 && layout.program_field > err ? layout.program_field - 1 : layout.program_field] = 0;
  return n;
}

static int failures = 0;

static void expect(const char *name, const StatusBlock &status, const Layout &layout, bool program,
                   const Change *changes, size_t count, const uint8_t *want, size_t want_len) {
  SetFrame got{};
  const size_t len = new_frame(status, layout, program, changes, count, got);
  if (len == want_len && std::memcmp(got.data(), want, want_len) == 0)
    return;
  failures++;
  std::printf("FAIL %s: got", name);
  for (size_t i = 0; i < len; i++)
    std::printf(" %02X", got[i]);
  std::printf("\n");
}

static uint32_t rng_state = 0x4A454241;
static uint8_t rng() {
  rng_state = rng_state * 1664525U + 1013904223U;
  return static_cast<uint8_t>(rng_state >> 24);
}

static int run() {
  // MOW: power, mode, flow, frequency, feed time, linkage, wave, error, feed, program, auto mode / flow /
  // frequency / wave, unused
  const StatusBlock mow{0x01, 1, 2, 70, 40, 10, 0, 1, 0x10, 0, 1, 1, 33, 20, 0, 0};
  {
    const uint8_t want[] = {0x02, 1, 2, 70, 40, 10, 0, 1, 0, 1, 1, 33, 20, 0, 0x00};
    expect("mow unchanged", mow, MOW, true, nullptr, 0, want, sizeof(want));
  }
  {
    const Change changes[] = {{3, 85}, {9, 1}};
    const uint8_t want[] = {0x02, 1, 2, 85, 40, 10, 0, 1, 1, 1, 1, 33, 20, 0, 0x00};
    expect("mow flow and feed", mow, MOW, true, changes, 2, want, sizeof(want));
  }
  {
    // the example without the program package: field 10 goes out as reported
    const Change changes[] = {{4, 45}};
    const uint8_t want[] = {0x02, 1, 2, 70, 45, 10, 0, 1, 0, 1, 1, 33, 20, 0, 0x00};
    expect("mow without program package", mow, MOW_PLAIN, false, changes, 1, want, sizeof(want));
  }
  {
    const uint8_t want[] = {0x02, 1, 2, 70, 40, 10, 0, 1, 0, 0, 1, 33, 20, 0, 0x00};
    expect("mow program field cleared", mow, MOW, false, nullptr, 0, want, sizeof(want));
  }
  {
    // error field, the unused byte and positions outside the status are not written
    const Change changes[] = {{8, 0xFF}, {15, 0xFF}, {0, 0xFF}, {200, 0xFF}};
    const uint8_t want[] = {0x02, 1, 2, 70, 40, 10, 0, 1, 0, 1, 1, 33, 20, 0, 0x00};
    expect("mow ignored fields", mow, MOW, true, changes, 4, want, sizeof(want));
  }
  // MDP: power, feed, speed, feed time, error, TimerON, auto mode, auto gears, unused
  const StatusBlock mdp{0x01, 1, 0, 66, 5, 0x10, 1, 1, 70, 0};
  {
    const uint8_t want[] = {0x02, 1, 0, 66, 5, 0, 1, 70, 0x00};
    expect("mdp without program", mdp, MDP, false, nullptr, 0, want, sizeof(want));
  }
  {
    const Change changes[] = {{3, 80}};
    const uint8_t want[] = {0x02, 1, 0, 80, 5, 1, 1, 70, 0x00};
    expect("mdp with program", mdp, MDP, true, changes, 1, want, sizeof(want));
  }
  {
    const Change changes[] = {{5, 0xFF}, {9, 0xFF}, {6, 1}};
    const uint8_t want[] = {0x02, 1, 0, 66, 5, 0, 1, 70, 0x00};
    expect("mdp ignored fields", mdp, MDP, false, changes, 3, want, sizeof(want));
  }
  {
    // no error field: the set frame carries every field
    const Layout plain{4, 0, 0};
    const StatusBlock status{0x01, 9, 8, 7, 6, 0};
    const uint8_t want[] = {0x02, 9, 8, 7, 6, 0x00};
    expect("no error field", status, plain, false, nullptr, 0, want, sizeof(want));
  }

  for (int round = 0; round < 200000; round++) {
    Layout layout{static_cast<uint8_t>(1 + rng() % MAX_FIELDS), 0, 0};
    if ((rng() & 3) != 0)
      layout.error_field = 1 + rng() % layout.fields;
    if ((rng() & 1) != 0) {
      layout.program_field = 1 + rng() % layout.fields;
      if (layout.program_field == layout.error_field)
        layout.program_field = 0;
    }
    const bool program = (rng() & 1) != 0;
    StatusBlock status{};
    for (size_t i = 0; i <= layout.fields; i++)
      status[i] = rng();
    Change changes[4];
    const size_t count = rng() % 5;
    for (size_t i = 0; i < count; i++)
      changes[i] = {static_cast<uint8_t>(rng() % (MAX_FIELDS + 4)), rng()};
    SetFrame a{};
    SetFrame b{};
    const size_t len_a = new_frame(status, layout, program, changes, count, a);
    const size_t len_b = first_frame(status, layout, program, changes, count, b);
    if (len_a != len_b || std::memcmp(a.data(), b.data(), len_a) != 0) {
      failures++;
      std::printf("FAIL random round %d (%u fields, error %u, program %u)\n", round, layout.fields, layout.error_field,
                  layout.program_field);
      if (failures > 10)
        break;
    }
  }
  std::printf("%s\n", failures == 0 ? "frame test OK" : "frame test FAILED");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

}  // namespace esphome::jebao

int main() { return esphome::jebao::run(); }

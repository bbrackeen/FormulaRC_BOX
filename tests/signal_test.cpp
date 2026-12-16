// PC test for RcSignal.h. Build and run from a Visual Studio developer prompt:
//   cl /EHsc tests\signal_test.cpp && .\signal_test.exe
#include <cstdio>
#include <cstdlib>
#include <random>
#include "../RcSignal.h"

static int failures = 0;
static void check(bool ok, const char *what)
{
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok)
    failures++;
}

// The pedal path as it was before: hard deadzone, no filter, raw logit curve
static int oldPedal(int pulse, float blend)
{
  int in = (pulse - 1500) * 2;
  if (abs(in) <= 25)
    in = 0;
  float input = (float)abs(in);
  float curved = (logit(input / 1000.0f) + 6) / 12 * 1000;
  return (int)(clampFloat(blend * curved + (1 - blend) * input, 0, 1000) + 0.5f);
}

struct Result { int changes; int peak; };

int main()
{
  // Idle: trim sits 12us off center, right on the old deadzone edge.
  // Noise is a few timer ticks (4us), plus a rare bad pulse.
  for (float blend : {0.0f, 0.7f, 1.5f})
  {
    std::mt19937 rng(1);
    std::normal_distribution<float> noise(0, 4);
    auto sample = [&](float base) { return (int)(floor((base + noise(rng)) / 4 + 0.5f) * 4); };

    PulseFilter calibration(0.25f, 20), filter(0.25f, 20);
    CenterDeadzone zone(25, 35);
    float sum = 0;
    for (int i = 0; i < 30; i++)
    {
      float v = calibration.update(sample(1512));
      if (i >= 5)
        sum += v;
    }
    float center = sum / 25;

    Result before = {0, 0}, after = {0, 0};
    int lastOld = 0, lastNew = 0;
    for (int i = 0; i < 3000; i++) // one minute at 50Hz
    {
      int pulse = i % 500 == 250 ? 1900 : sample(1512);
      int o = oldPedal(pulse, blend);
      float v = fabs(zone.update(pulseToAxis(filter.update(pulse), 1000, center, 2000)));
      int n = (int)(adjustedLogitCurve(v, 1, blend) + 0.5f);
      before.changes += o != lastOld;
      after.changes += n != lastNew;
      if (i % 500 != 250 && o > before.peak)
        before.peak = o;
      if (n > after.peak)
        after.peak = n;
      lastOld = o;
      lastNew = n;
    }
    printf("idle 60s, blend %.1f: before %d changes, peak %.1f%% | after %d changes, peak %.1f%%\n",
           blend, before.changes, before.peak / 10.0, after.changes, after.peak / 10.0);
    check(after.changes == 0 && after.peak == 0, "idle output is silent");
  }

  // Slowly squeezing: noise at any pedal position near the edge must not jump much
  {
    std::mt19937 rng(2);
    std::normal_distribution<float> noise(0, 4);
    PulseFilter filter(0.25f, 20);
    CenterDeadzone zone(25, 35);
    float worst = 0, last = 0;
    for (int i = 0; i < 4000; i++)
    {
      float pulse = floor((1500 + i * 0.01f + noise(rng)) / 4 + 0.5f) * 4;
      float n = adjustedLogitCurve(zone.update(pulseToAxis(filter.update((uint16_t)pulse), 1000, 1500, 2000)), 1, 0.7f);
      worst = fmax(worst, fabs(n - last));
      last = n;
    }
    printf("slow squeeze, knob at 50%%: worst single step %.1f%%\n", worst / 10);
    check(worst < 60, "light throttle has no big jumps");
  }

  // Response time for a full-speed movement
  {
    PulseFilter filter(0.25f, 20);
    for (int i = 0; i < 10; i++)
      filter.update(1500);
    float first = filter.update(2000), second = filter.update(2000);
    check(first == 1500 && second == 2000, "full movement arrives one pulse later");
  }

  // Curves: monotonic, start at 0, and reach full
  {
    bool rising = true, ends = true;
    for (float blend = -0.1f; blend <= 1.5f; blend += 0.1f)
    {
      float last = 0;
      for (int i = 0; i <= 1000; i++)
      {
        float v = adjustedLogitCurve((float)i, 1, blend);
        if (v < last - 2) // 0.2%: the lowest knob settings dip by 0.1% just below full
          rising = false;
        last = v;
      }
      ends = ends && adjustedLogitCurve(0, 1, blend) == 0 && last > 999;
    }
    check(rising, "pedal curve never goes backwards");
    check(ends, "pedal curve covers 0 to 100%");
  }

  // Steering range and Xbox deadzone skip
  {
    CenterDeadzone zone(25, 35);
    check(zone.update(pulseToAxis(1000, 1000, 1512, 2000)) == -1000 && zone.update(pulseToAxis(2000, 1000, 1512, 2000)) == 1000,
          "full lock both ways with an off-center trim");
    check(skipGameDeadzone(0, 150) == 0 && skipGameDeadzone(1000, 150) == 1000 && skipGameDeadzone(-1000, 150) == -1000 &&
              skipGameDeadzone(1, 150) > 150,
          "Xbox steering skips the game deadzone");
  }

  // Steering response on the Xbox build: a quick turn to 60%, into a game that eases
  // the steering in (first-order, 150ms, an assumption for comparison only)
  {
    int baseline = 0, quickest = 0;
    for (int knob = 0; knob <= 2; knob++)
    {
      float quickness = knob / 2.0f;
      PulseFilter filter(0.25f, 20);
      CenterDeadzone zone(25, 35);
      TurnBoost boost(0.15f);
      float game = 0, held = 0;
      int reached = -1;
      bool wrongWay = false;
      for (int ms = 0; ms < 2000; ms++)
      {
        if (ms % 18 == 0)
        {
          int wheel = ms < 180 ? 0 : (ms < 1200 ? (int)fmin(300, (ms - 180) * 3) : 0);
          float v = zone.update(pulseToAxis(filter.update(1500 + wheel), 1000, 1500, 2000));
          v = applySteeringExponent(v, 1.64f + (0.9f - 1.64f) * quickness);
          v = boost.update(v, 0.6f * quickness, true);
          held = skipGameDeadzone(v, 150);
          wrongWay = wrongWay || held < 0;
        }
        game += (held - game) / 150;
        if (reached < 0 && game >= 400)
          reached = ms - 180;
      }
      printf("turn to 60%%, %s: game reaches 40%% steering after %dms\n",
             knob == 0 ? "knob 0" : knob == 1 ? "knob half" : "knob full", reached);
      check(!wrongWay, "releasing never steers the other way");
      if (knob == 0)
        baseline = reached;
      if (knob == 2)
        quickest = reached;
    }
    check(quickest > 0 && quickest < baseline * 0.6f, "full knob cuts the time by at least 40%");

    for (int wheel : {250, 500, 750, 1000})
    {
      CenterDeadzone zone(25, 35);
      float v = zone.update((float)wheel);
      printf("wheel %d%%: stick %.0f%% at knob 0, %.0f%% at half, %.0f%% at full\n", wheel / 10,
             skipGameDeadzone(applySteeringExponent(v, 1.64f), 150) / 10,
             skipGameDeadzone(applySteeringExponent(v, 1.27f), 150) / 10,
             skipGameDeadzone(applySteeringExponent(v, 0.9f), 150) / 10);
    }

    // Idle noise and single bad pulses must stay silent at full knob
    std::mt19937 rng(3);
    std::normal_distribution<float> noise(0, 3);
    PulseFilter filter(0.25f, 20);
    CenterDeadzone zone(25, 35);
    TurnBoost boost(0.15f);
    bool silent = true;
    for (int i = 0; i < 3000; i++)
    {
      uint16_t pulse = i % 250 == 125 ? 1540 : (uint16_t)(1500 + noise(rng));
      silent = silent && boost.update(zone.update(pulseToAxis(filter.update(pulse), 1000, 1500, 2000)), 0.6f, true) == 0;
    }
    check(silent, "steering idle stays silent at full knob");
  }

  // Buttons
  {
    Hysteresis button(150, 300);
    int changes = 0;
    bool last = false;
    for (int i = 0; i < 1000; i++)
    {
      bool now = button.update((float)(rand() % 30)); // resting near 1000us
      changes += now != last;
      last = now;
    }
    check(changes == 0, "button resting near 0 never presses itself");
    check(button.update(1000) && button.update(500) && !button.update(0), "button presses and releases");
  }

  printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
  return failures;
}

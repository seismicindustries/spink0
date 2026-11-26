/// @file
/// Host tests for StartDiagnostics, driven as the audio callback drives it: one call per
/// buffer, read by take() once a second.

#include <catch.hpp>

#include "StartDiagnostics.h"

TEST_CASE("The largest filter error keeps its sign", "[StartDiagnostics]")
{
  sl::pi::StartDiagnostics d;
  d.buffer(120, 0);
  d.buffer(-450, 0);
  d.buffer(300, 0);
  CHECK(d.take().largestFilterErrorUs == -450);
}

TEST_CASE("The output time against the DAC time gives its lowest and highest value",
  "[StartDiagnostics]")
{
  sl::pi::StartDiagnostics d;
  d.buffer(0, -3100);
  d.buffer(0, -2900);
  d.buffer(0, -3050);
  const auto report = d.take();
  CHECK(report.dacBuffers == 3);
  CHECK(report.dacDifferenceMinUs == -3100);
  CHECK(report.dacDifferenceMaxUs == -2900);
}

TEST_CASE("Buffers without a DAC time leave the DAC values out", "[StartDiagnostics]")
{
  sl::pi::StartDiagnostics d;
  d.buffer(10, sl::pi::StartDiagnostics::k_noDacTime);
  d.buffer(20, -3000);
  d.buffer(30, sl::pi::StartDiagnostics::k_noDacTime);
  const auto report = d.take();
  CHECK(report.dacBuffers == 1);
  CHECK(report.dacDifferenceMinUs == -3000);
  CHECK(report.dacDifferenceMaxUs == -3000);
}

TEST_CASE("take() starts the next interval empty", "[StartDiagnostics]")
{
  sl::pi::StartDiagnostics d;
  d.buffer(800, -5000);
  d.take();
  d.buffer(10, -3000);
  const auto report = d.take();
  CHECK(report.largestFilterErrorUs == 10);
  CHECK(report.dacBuffers == 1);
  CHECK(report.dacDifferenceMinUs == -3000);
  CHECK(report.dacDifferenceMaxUs == -3000);
  CHECK(d.take().dacBuffers == 0);
}

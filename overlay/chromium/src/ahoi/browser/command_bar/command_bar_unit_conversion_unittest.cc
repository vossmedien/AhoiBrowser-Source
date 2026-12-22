// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_unit_conversion.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi {
namespace {

TEST(CommandBarUnitConversionTest, ConvertsCommonGermanUnits) {
  const auto length = EvaluateUnitConversionInput(u"15 km in meilen");
  ASSERT_TRUE(length.has_value());
  EXPECT_EQ(length->result, u"9.32 mi");
  EXPECT_EQ(length->equation, u"15 km = 9.32 mi");

  const auto mass = EvaluateUnitConversionInput(u"2,5 kg in lb");
  ASSERT_TRUE(mass.has_value());
  EXPECT_EQ(mass->result, u"5,51 lb");
  EXPECT_EQ(mass->equation, u"2,5 kg = 5,51 lb");
}

TEST(CommandBarUnitConversionTest, ConvertsTemperatureAndAcceptsTo) {
  const auto temperature = EvaluateUnitConversionInput(u"32 F to C");
  ASSERT_TRUE(temperature.has_value());
  EXPECT_EQ(temperature->result, u"0 °C");
}

TEST(CommandBarUnitConversionTest, PreservesSmallValuesAndTypedPrecision) {
  const auto millimetres = EvaluateUnitConversionInput(u"1 mm in m");
  ASSERT_TRUE(millimetres.has_value());
  EXPECT_EQ(millimetres->equation, u"1 mm = 0.001 m");

  const auto kilometres = EvaluateUnitConversionInput(u"0.001 km in m");
  ASSERT_TRUE(kilometres.has_value());
  EXPECT_EQ(kilometres->equation, u"0.001 km = 1 m");

  const auto precise = EvaluateUnitConversionInput(u"1,234 km in m");
  ASSERT_TRUE(precise.has_value());
  EXPECT_EQ(precise->equation, u"1,234 km = 1234 m");

  const auto kilograms = EvaluateUnitConversionInput(u"2,5 kg in lb");
  ASSERT_TRUE(kilograms.has_value());
  EXPECT_EQ(kilograms->equation, u"2,5 kg = 5,51 lb");
}

TEST(CommandBarUnitConversionTest, RejectsAmbiguousOrIncompatibleInput) {
  for (std::u16string_view input :
       {u"15 km", u"15 km in kg", u"15 km in", u"hello world", u"42"}) {
    EXPECT_FALSE(EvaluateUnitConversionInput(input).has_value());
  }
}

}  // namespace
}  // namespace ahoi

// Unit tests for reading a favorite number aloud. Run: colcon test --packages-select fun_core
// The first tests are the worked examples in docs/Keypad scene favorite number — behavior spec.md.pdf.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "fun_core/number_words.hpp"

using fun_core::read_number;
using Words = std::vector<std::string>;

namespace
{
// The words after the opener, checking that the opener is played.
Words with_opener(const std::string & entry)
{
  const auto reading = read_number(entry);
  EXPECT_TRUE(reading.opener) << "entry " << entry;
  return reading.words;
}
}  // namespace

// ---------- the worked examples from the spec ----------

TEST(ReadNumber, NormalNumbers)
{
  EXPECT_EQ(with_opener("158204"),
    (Words{"one", "hundred", "fifty", "eight", "thousand", "two", "hundred", "four"}));
  EXPECT_EQ(with_opener("1582"), (Words{"one", "thousand", "five", "hundred", "eighty", "two"}));
  EXPECT_EQ(with_opener("101"), (Words{"one", "hundred", "one"}));
}

TEST(ReadNumber, EmptyGroupsAreSkipped)
{
  EXPECT_EQ(with_opener("1000001"), (Words{"one", "million", "one"}));
}

TEST(ReadNumber, LeadingZerosAreDropped)
{
  EXPECT_EQ(with_opener("007"), (Words{"seven"}));
}

TEST(ReadNumber, SixteenNinesReachQuadrillion)
{
  const Words group = {"nine", "hundred", "ninety", "nine"};
  Words expected = {"nine", "quadrillion"};
  for (const char * name : {"trillion", "billion", "million", "thousand", ""}) {
    expected.insert(expected.end(), group.begin(), group.end());
    if (*name) {
      expected.push_back(name);
    }
  }
  EXPECT_EQ(with_opener("9999999999999999"), expected);
}

TEST(ReadNumber, ZeroHasItsOwnLineAndNoOpener)
{
  for (const char * entry : {"0", "000", "0000000000000000"}) {
    const auto reading = read_number(entry);
    EXPECT_FALSE(reading.opener) << "entry " << entry;
    EXPECT_EQ(reading.words, (Words{"not_zero"})) << "entry " << entry;
  }
}

TEST(ReadNumber, SixtyFourIsShouted)
{
  EXPECT_EQ(with_opener("64"), (Words{"sixty_four"}));
  EXPECT_EQ(with_opener("064"), (Words{"sixty_four"}));
}

TEST(ReadNumber, LetterInTheOnesPlace)
{
  EXPECT_EQ(with_opener("48f"), (Words{"four", "hundred", "eighty", "f"}));
  EXPECT_EQ(with_opener("2b"), (Words{"twenty", "b"}));
  EXPECT_EQ(with_opener("1b"), (Words{"ten", "b"}));
}

TEST(ReadNumber, LetterInTheTensPlace)
{
  EXPECT_EQ(with_opener("b5"), (Words{"b", "five"}));
  EXPECT_EQ(with_opener("a0"), (Words{"a", "zero"}));
  EXPECT_EQ(with_opener("4d7"), (Words{"four", "hundred", "d", "seven"}));
}

TEST(ReadNumber, LetterInTheHundredsAndThousandsPlace)
{
  EXPECT_EQ(with_opener("12a34"),
    (Words{"twelve", "thousand", "a", "hundred", "thirty", "four"}));
  EXPECT_EQ(with_opener("f000"), (Words{"f", "thousand"}));
}

TEST(ReadNumber, LettersOnlyAreSpelled)
{
  EXPECT_EQ(with_opener("face"), (Words{"f", "a", "c", "e"}));
}

// ---------- edges the examples do not cover ----------

TEST(ReadNumber, OneToTwentyIsOneClipAndRoundTensHaveNoOnes)
{
  EXPECT_EQ(with_opener("7"), (Words{"seven"}));
  EXPECT_EQ(with_opener("10"), (Words{"ten"}));
  EXPECT_EQ(with_opener("13"), (Words{"thirteen"}));
  EXPECT_EQ(with_opener("20"), (Words{"twenty"}));
  EXPECT_EQ(with_opener("21"), (Words{"twenty", "one"}));
  EXPECT_EQ(with_opener("90"), (Words{"ninety"}));
  EXPECT_EQ(with_opener("99"), (Words{"ninety", "nine"}));
}

TEST(ReadNumber, ZerosInsideAGroup)
{
  EXPECT_EQ(with_opener("100"), (Words{"one", "hundred"}));
  EXPECT_EQ(with_opener("110"), (Words{"one", "hundred", "ten"}));
  EXPECT_EQ(with_opener("1000"), (Words{"one", "thousand"}));
  EXPECT_EQ(with_opener("1001"), (Words{"one", "thousand", "one"}));
  EXPECT_EQ(with_opener("1000000"), (Words{"one", "million"}));
  EXPECT_EQ(with_opener("a00"), (Words{"a", "hundred"}));
}

TEST(ReadNumber, LeadingZerosBeforeALetter)
{
  EXPECT_EQ(with_opener("0a"), (Words{"a"}));
  EXPECT_EQ(with_opener("1a0"), (Words{"one", "hundred", "a", "zero"}));
}

TEST(ReadNumber, SpecialCasesOnlyForDigitsAlone)
{
  EXPECT_EQ(with_opener("64a"), (Words{"six", "hundred", "forty", "a"}));
  EXPECT_EQ(with_opener("640"), (Words{"six", "hundred", "forty"}));
}

TEST(ReadNumber, UpperCaseAndOtherCharacters)
{
  EXPECT_EQ(with_opener("FACE"), (Words{"f", "a", "c", "e"}));
  EXPECT_EQ(with_opener("1 5*8"), (Words{"one", "hundred", "fifty", "eight"}));
}

TEST(ReadNumber, EmptySaysNothing)
{
  const auto reading = read_number("");
  EXPECT_FALSE(reading.opener);
  EXPECT_TRUE(reading.words.empty());
}

#pragma once
// How the character says a favorite number typed on the keypad (Reconciliation).
// The rules are the "Reading rules" in docs/Keypad scene favorite number — behavior spec.md.pdf.
// No ROS here, so it can be unit tested (see test/test_number_words.cpp).
//
// Each word is the end of a clip ID: the scene plays "rc_" + word. The words are
//   "zero" .. "nineteen", "twenty" .. "ninety" (round tens), "hundred",
//   "thousand" .. "quadrillion", "a" .. "f" (letters), and two whole lines:
//   "not_zero" ("Zero. My favorite number is not zero.") and "sixty_four" ("Sixty-four!").

#include <string>
#include <vector>

namespace fun_core
{

struct NumberReading
{
  bool opener = true;  // play "No way! My favorite number is also..." before the words
  std::vector<std::string> words;
};

// `entry` is the keys as typed: '0'-'9' and 'a'-'f' (upper case works too; other characters are
// skipped). Letters stand in for digits in their place. Up to 21 characters can be read
// (quintillion); the keypad scene stops at 16. An empty entry gives no opener and no words.
NumberReading read_number(const std::string & entry);

}  // namespace fun_core

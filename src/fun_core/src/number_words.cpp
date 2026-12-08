#include "fun_core/number_words.hpp"

#include <algorithm>
#include <cctype>

namespace fun_core
{

namespace
{
const char * const SMALL[] = {
  "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten",
  "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen",
  "nineteen",
};
const char * const TENS[] = {
  "", "ten", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety",
};
// The name of each group of three, counted from the right.
const char * const GROUP_NAMES[] = {
  "", "thousand", "million", "billion", "trillion", "quadrillion", "quintillion",
};
const size_t MAX_CHARS = 3 * (sizeof(GROUP_NAMES) / sizeof(GROUP_NAMES[0]));

bool is_digit(char c)
{
  return c >= '0' && c <= '9';
}

// The word for one place: a digit's name, or the letter itself.
std::string place_word(char c)
{
  return is_digit(c) ? SMALL[c - '0'] : std::string(1, c);
}

// One group of exactly three places: hundreds, tens, ones.
void read_group(const std::string & group, std::vector<std::string> & words)
{
  const char hundreds = group[0];
  const char tens = group[1];
  const char ones = group[2];
  if (hundreds != '0') {
    words.push_back(place_word(hundreds));
    words.push_back("hundred");
  }
  if (is_digit(tens) && is_digit(ones)) {
    const int n = (tens - '0') * 10 + (ones - '0');
    if (n > 0 && n < 20) {
      words.push_back(SMALL[n]);
    } else if (n >= 20) {
      words.push_back(TENS[n / 10]);  // 21-99 are two clips; a round ten is one
      if (n % 10 != 0) {
        words.push_back(SMALL[n % 10]);
      }
    }
  } else if (is_digit(tens)) {
    // A letter in the ones place: "B", "ten B", "twenty B".
    if (tens != '0') {
      words.push_back(TENS[tens - '0']);
    }
    words.push_back(place_word(ones));
  } else {
    // A letter in the tens place cannot become "-ty": the letter, then the ones place on its
    // own, "zero" included ("A zero").
    words.push_back(place_word(tens));
    words.push_back(place_word(ones));
  }
}
}  // namespace

NumberReading read_number(const std::string & typed)
{
  std::string entry;
  for (char c : typed) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (is_digit(c) || (c >= 'a' && c <= 'f')) {
      entry += c;
    }
  }
  entry = entry.substr(0, MAX_CHARS);

  NumberReading reading;
  if (entry.empty()) {
    reading.opener = false;
    return reading;
  }

  // 1. Special cases, only for an entry of digits alone. Leading zeros do not matter.
  const size_t first = entry.find_first_not_of('0');
  if (std::all_of(entry.begin(), entry.end(), is_digit)) {
    if (first == std::string::npos) {
      reading.opener = false;  // the line says it all: "Zero. My favorite number is not zero."
      reading.words = {"not_zero"};
      return reading;
    }
    if (entry.substr(first) == "64") {
      reading.words = {"sixty_four"};
      return reading;
    }
  }

  // 2. Letters only: each letter in order, no place words.
  if (std::none_of(entry.begin(), entry.end(), is_digit)) {
    for (char c : entry) {
      reading.words.push_back(std::string(1, c));
    }
    return reading;
  }

  // 3. A number. There is a nonzero place here, since a zero entry was handled above.
  std::string number = entry.substr(first);
  number.insert(0, (3 - number.size() % 3) % 3, '0');  // whole groups of three
  const size_t groups = number.size() / 3;
  for (size_t i = 0; i < groups; i++) {
    const std::string group = number.substr(i * 3, 3);
    if (group == "000") {
      continue;
    }
    read_group(group, reading.words);
    const size_t name = groups - 1 - i;
    if (name > 0) {
      reading.words.push_back(GROUP_NAMES[name]);
    }
  }
  return reading;
}

}  // namespace fun_core

# Coding Standards: C++

These rules apply to all C++ code in this repository. If something isn't covered
here, follow the [Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html).

## Formatting

- **Indentation:** 4 spaces, no tabs. A continuation line is indented 8 spaces.
- **Line length:** no hard limit. Break long lines where that reads better,
  not to reach a column count.
- **Braces:** the opening brace goes on the same line as the statement, function
  or class (`if (x) {`, `void f() {`, `class Foo {`).
- **Access specifiers** (`public:`, `protected:`, `private:`) line up with the
  `class` keyword, not indented. Put them in the order `public`, `protected`, `private`.
- **Pointers and references:** the `*` or `&` goes next to the variable name:
  `int *p`, `const std::string &name`.
- **Namespaces:** don't indent code inside a namespace. Close every namespace with a comment:
  `}  // namespace sensor`.
- **Constructor initializer lists:** start on a new line with `:`, indented 4 spaces.

## Braces and guard clauses

Braces are required on every `if`, `else`, `for`, `while` and `do`.

The one exception is a **guard clause**: a single `return`, `break`, `continue`
or `throw` that leaves early. A guard may drop its braces, but then it must sit
on the **same line** as its condition:

```cpp
if (samples_.empty()) return 0.0;                          // good
if (capacity == 0) throw std::invalid_argument("empty");   // good

if (samples_.empty())                                      // bad: braceless body on the next line
    return 0.0;
```

A guard with more than one statement uses braces as normal.

## Vertical spacing

Code should be spacious:

- Put **a blank line after a group of guard clauses**, to separate them from the
  main body of the function.
- Separate logical steps inside a function with a blank line.
- Put one blank line between functions, and between groups of members in a class.
- Never put more than one blank line in a row.

## Naming

| Kind                                   | Style                  | Example                   |
|----------------------------------------|------------------------|---------------------------|
| Classes, structs, type aliases, enums, concepts | `PascalCase`  | `SensorBuffer`            |
| Functions and methods (including getters) | `camelCase`         | `push()`, `average()`, `size()` |
| Variables and parameters               | `snake_case`           | `sample_count`            |
| Data members of a class                | `snake_case_` (trailing underscore) | `capacity_`  |
| Data members of a plain struct         | `snake_case`           | `timestamp`               |
| Constants (`constexpr`, `const` at namespace or static scope), enumerators | `kPascalCase` | `kDefaultCapacity` |
| Macros                                 | `UPPER_SNAKE_CASE`     | `SENSOR_ASSERT`           |
| Namespaces                             | `snake_case`           | `sensor`                  |
| Template parameters                    | `PascalCase`           | `typename ValueType`      |
| Files                                  | `snake_case`           | `sensor_buffer.cc`, `sensor_buffer.h` |

## Headers

- Every header has an include guard named after its path, with a trailing underscore.
  Don't use `#pragma once`.
- Include order, with a blank line between groups:
  1. The header for this `.cc` file
  2. C system headers (`<unistd.h>`)
  3. C++ standard library headers (`<vector>`)
  4. Other libraries' headers
  5. This project's headers
- Sort the includes inside each group alphabetically.

## Language rules

- **Exceptions are allowed.** Use them for errors the caller can't reasonably
  expect to handle locally. Throw standard exception types, or types derived
  from them. Throw by value, catch by `const &`.
- Mark constructors that take one argument `explicit`.
- Prefer `std::unique_ptr` for ownership. Use `std::shared_ptr` only when
  ownership really is shared. A raw pointer never owns what it points to.
- Use `const` wherever it applies: on methods, references and local variables.
- Use `override` on overriding virtual functions; don't repeat `virtual` there.
- Use `auto` when the type is obvious from the right-hand side or is noisy
  (iterators). Don't use it to hide an important type.
- Use `nullptr`, not `NULL` or `0`.
- Never write `using namespace` in a header.

## Comments

- Use `//` comments.
- Document every public class and method in its header: what it does, what its
  parameters mean, what it returns, and what it throws.

## Example

```cpp
#ifndef SENSOR_SENSOR_BUFFER_H_
#define SENSOR_SENSOR_BUFFER_H_

#include <cstddef>
#include <vector>

namespace sensor {

constexpr std::size_t kDefaultCapacity = 1024;

// Fixed-capacity buffer of sensor samples.
class SensorBuffer {
public:
    // Throws std::invalid_argument if capacity is 0.
    explicit SensorBuffer(std::size_t capacity = kDefaultCapacity);

    // Appends a sample. Returns false if the buffer is full.
    bool push(double sample);

    // Returns the mean of all samples, or 0.0 if the buffer is empty.
    double average() const;

    std::size_t size() const { return samples_.size(); }

private:
    std::vector<double> samples_;
    std::size_t capacity_;
};

}  // namespace sensor

#endif  // SENSOR_SENSOR_BUFFER_H_
```

```cpp
#include "sensor/sensor_buffer.h"

#include <numeric>
#include <stdexcept>

namespace sensor {

SensorBuffer::SensorBuffer(std::size_t capacity)
    : capacity_(capacity) {
    if (capacity == 0) throw std::invalid_argument("capacity must be positive");

    samples_.reserve(capacity);
}

bool SensorBuffer::push(double sample) {
    if (samples_.size() >= capacity_) return false;

    samples_.push_back(sample);
    return true;
}

double SensorBuffer::average() const {
    if (samples_.empty()) return 0.0;

    const double *first = samples_.data();
    double sum = std::accumulate(first, first + samples_.size(), 0.0);

    return sum / static_cast<double>(samples_.size());
}

}  // namespace sensor
```

## Formatter

Use `clang-format` with this `.clang-format` file. It cannot add the blank line
after guard clauses, so add that by hand.

```yaml
BasedOnStyle: Google
IndentWidth: 4
ContinuationIndentWidth: 8
AccessModifierOffset: -4
ColumnLimit: 0
PointerAlignment: Right
ReferenceAlignment: Right
DerivePointerAlignment: false
AllowShortIfStatementsOnASingleLine: WithoutElse
AllowShortLoopsOnASingleLine: false
AllowShortFunctionsOnASingleLine: InlineOnly
EmptyLineBeforeAccessModifier: LogicalBlock
MaxEmptyLinesToKeep: 1
```

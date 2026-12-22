#pragma once
#include <cstdlib>
#include <iostream>
#include <string_view>

inline int failures = 0;

inline void Check(bool a_ok, std::string_view a_name)
{
	if (!a_ok) {
		std::cerr << "FAILED: " << a_name << '\n';
		++failures;
	}
}

// For what the rest of a test can't do without.
inline void Require(bool a_ok, std::string_view a_name)
{
	Check(a_ok, a_name);
	if (!a_ok) {
		std::exit(1);
	}
}

// What main() returns.
[[nodiscard]] inline int Finish(std::string_view a_name)
{
	if (!failures) {
		std::cout << a_name << " cases passed\n";
	}
	return failures != 0;
}

// The same for a test that can't run on this machine; ctest shows it as skipped.
[[nodiscard]] inline int Skip(std::string_view a_why)
{
	std::cout << "SKIPPED: " << a_why << '\n';
	return 77;
}

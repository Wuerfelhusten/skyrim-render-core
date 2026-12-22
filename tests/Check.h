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

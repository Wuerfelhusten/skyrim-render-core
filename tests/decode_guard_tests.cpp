// The game layer's guard against broken memory, which needs no game: a fault is caught, a lock is
// given back, and other exceptions pass.
#include "Check.h"

#include "../game/src/Guard.h"

#include <cstring>

namespace
{
	using render::game::detail::Access;
	using render::game::detail::Guarded;
	using render::game::detail::GuardedLocked;

	bool Passes(unsigned long a_code)
	{
		__try {
			(void)Guarded([&] { RaiseException(a_code, 0, 0, nullptr); });
			return false;
		} __except (GetExceptionCode() == a_code ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
			return true;
		}
	}
}

int main()
{
	auto* const page = static_cast<volatile int*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS));
	Require(page != nullptr, "page");
	int       value = 0;
	const int good = 7;
	Check(Guarded([&] { value = good; }) && value == 7, "a good read");
	Check(!Guarded([&] { value = *page; }), "a bad read");
	Check(!Guarded([&] { std::memcpy(&value, const_cast<const int*>(page), sizeof(value)); }) && value == 7, "a bad copy");
	Check(Passes(EXCEPTION_INT_DIVIDE_BY_ZERO) && Passes(0xE06D7363), "anything else is not swallowed");

	int        held = 0, taken = 0;
	const auto lock = [&] {
		++held, ++taken;
		return true;
	};
	const auto unlock = [&] { --held; };
	Check(GuardedLocked(lock, unlock, [&] { value = held; }) == Access::kRead && value == 1 && held == 0, "read under the lock");
	Check(GuardedLocked(lock, unlock, [&] { value = *page; }) == Access::kFault && held == 0 && taken == 2, "a fault gives the lock back");
	Check(GuardedLocked([] { return false; }, unlock, [&] { value = 99; }) == Access::kBusy && value != 99 && held == 0, "a lock that is taken");
	Check(GuardedLocked([&] { return *page != 0; }, unlock, [&] {}) == Access::kFault && held == 0, "a fault in the lock itself");
	std::cout << (failures ? "decode guard tests failed\n" : "decode guard tests passed\n");
	return failures ? 1 : 0;
}

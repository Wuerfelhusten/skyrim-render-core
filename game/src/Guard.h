#pragma once
// Include after RE/Skyrim.h, which refuses to come after Windows.
#include <Windows.h>

#include <cstdint>

namespace render::game::detail
{
	enum class Access : std::uint8_t
	{
		kRead,
		kBusy,
		kFault,
	};

	// Only what reading freed or broken memory raises. The rest is a bug and must surface.
	inline int OnMemoryFault(unsigned long a_code)
	{
		return a_code == EXCEPTION_ACCESS_VIOLATION || a_code == EXCEPTION_IN_PAGE_ERROR ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
	}

	// The game's objects are someone else's memory, so a bad one is skipped rather than taking the
	// game down. A fault runs no C++ destructors: a_read must not create an object that has one, so
	// it neither allocates nor takes a lock.
	template <class Read>
	[[nodiscard]] bool Guarded(const Read& a_read)
	{
		__try {
			a_read();
			return true;
		} __except (OnMemoryFault(GetExceptionCode())) {
			return false;
		}
	}

	// The same under a lock, which is given back after a fault too. a_lock returns whether it got it.
	template <class Lock, class Unlock, class Read>
	[[nodiscard]] Access GuardedLocked(const Lock& a_lock, const Unlock& a_unlock, const Read& a_read)
	{
		__try {
			if (!a_lock()) {
				return Access::kBusy;
			}
			__try {
				a_read();
			} __finally {
				a_unlock();
			}
			return Access::kRead;
		} __except (OnMemoryFault(GetExceptionCode())) {
			return Access::kFault;
		}
	}
}

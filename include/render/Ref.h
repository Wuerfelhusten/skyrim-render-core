#pragma once
#include <utility>

namespace render
{
	namespace detail
	{
		// a_object is any COM interface.
		void AddRef(void* a_object) noexcept;
		void Release(void* a_object) noexcept;
	}

	// Owning COM pointer that also works with forward-declared interfaces: the public headers
	// bring no Windows header, as CommonLib refuses to be included after one.
	template <class T>
	class Ref
	{
	public:
		Ref() = default;
		Ref(std::nullptr_t) {}
		// Shares: adds a reference of its own.
		explicit Ref(T* a_object) :
			object(a_object)
		{
			if (object) {
				detail::AddRef(object);
			}
		}
		Ref(const Ref& a_other) :
			Ref(a_other.object) {}
		Ref(Ref&& a_other) noexcept :
			object(std::exchange(a_other.object, nullptr)) {}
		~Ref()
		{
			if (object) {
				detail::Release(object);
			}
		}
		Ref& operator=(Ref a_other) noexcept
		{
			std::swap(object, a_other.object);
			return *this;
		}

		[[nodiscard]] T* Get() const { return object; }
		explicit         operator bool() const { return object != nullptr; }
		T*               operator->() const { return object; }

		// For creation functions, which hand over their reference.
		[[nodiscard]] T** Put()
		{
			*this = nullptr;
			return &object;
		}

	private:
		// members
		T* object = nullptr;
	};
}

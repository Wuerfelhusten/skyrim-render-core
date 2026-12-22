#include <render/Camera.h>

int main()
{
	const auto view = render::Frame({ { -1.f, -1.f, -1.f }, { 1.f, 1.f, 1.f } }, {});
	return view.eye.y > 0.f ? 0 : 1;
}

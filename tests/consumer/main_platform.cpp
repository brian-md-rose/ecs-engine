// Uses engine::platform: proves the target exists and links (it is not run in CI, since it needs no display).
#include "application/application.hpp"

int main()
{
	return sizeof(engine::application::Application) > 0 ? 0 : 1;
}

// The old path of a moved header keeps compiling for one release (CHANGELOG, "Deprecated"). Delete this file
// together with core/typename.hpp when the forwarding header is removed.
#include "core/typename.hpp"

#include <string_view>

[[maybe_unused]] static std::string_view ForwardedTypeName()
{
	return engine::core::TypeName<int>();
}

#pragma once

#include <entt/entt.hpp>
#include <string_view>

namespace Derivia::Reflection
{

entt::meta_ctx& Context();

template <typename T>
entt::meta_factory<T> RegisterType(std::string_view name)
{
  return entt::meta<T>(Context()).type(entt::hashed_string{ name.data() });
}
} // namespace Derivia::Reflection

#define DERIVIA_REGISTER_TYPE(Type) ::Derivia::Reflection::RegisterType<Type>(#Type)
#define DERIVIA_REGISTER_FIELD(Type, Field) .data<&Type::Field>(entt::hashed_string{ #Field })

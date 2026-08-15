#pragma once

#include <entt/entt.hpp>
#include <string_view>

namespace Derivia::Reflection
{
    // 全局的 entt::meta 反射上下文只有一份，宏负责往里面注册类型/字段。
    // 使用方式:
    //   struct Vec3 { float x, y, z; };
    //   DERIVIA_REGISTER_TYPE(Vec3)
    //       DERIVIA_REGISTER_FIELD(Vec3, x)
    //       DERIVIA_REGISTER_FIELD(Vec3, y)
    //       DERIVIA_REGISTER_FIELD(Vec3, z);

    entt::meta_ctx& Context();

    template <typename T>
    entt::meta_factory<T> RegisterType(std::string_view name)
    {
        return entt::meta<T>(Context()).type(entt::hashed_string{name.data()});
    }
}

#define DERIVIA_REGISTER_TYPE(Type) ::Derivia::Reflection::RegisterType<Type>(#Type)
#define DERIVIA_REGISTER_FIELD(Type, Field) .data<&Type::Field>(entt::hashed_string{#Field})

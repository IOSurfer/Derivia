#include "DeriviaCore/Reflection/Reflection.hpp"

namespace Derivia::Reflection
{
entt::meta_ctx& Context()
{
  static entt::meta_ctx ctx{};
  return ctx;
}
} // namespace Derivia::Reflection

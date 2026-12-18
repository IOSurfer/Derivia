#include "WorldECS.hpp"

namespace Derivia::Runtime
{
Entity WorldECS::CreateEntity()
{
  const Entity e = nextEntity_++;
  alive_.insert(e);
  return e;
}

void WorldECS::DestroyEntity(Entity e)
{
  if (!alive_.erase(e))
    return;
  for (auto& [type, pool] : pools_)
    pool->Remove(e);
}

bool WorldECS::Alive(Entity e) const
{
  return alive_.contains(e);
}

void WorldECS::EnsureAlive(Entity e) const
{
  if (!Alive(e))
    throw std::invalid_argument("Invalid or destroyed ECS entity");
}

void WorldECS::AddSystem(std::string name, SystemFn fn)
{
  if (name.empty() || !fn)
    throw std::invalid_argument("Invalid ECS system");
  systems_.emplace_back(std::move(name), std::move(fn));
}

void WorldECS::RunSystems(double dt)
{
  for (auto& [name, fn] : systems_)
    fn(*this, dt);
}
} // namespace Derivia::Runtime

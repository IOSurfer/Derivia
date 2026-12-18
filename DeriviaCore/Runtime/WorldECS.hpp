#pragma once
#include "DeriviaCore/Geoscience/Specimen.hpp"
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Derivia::Runtime
{
using Entity = std::uint64_t;

struct TransformComponent
{
  int cell = 0;
  double eastMeters = 0.0;
  double northMeters = 0.0;
  double elevationMeters = 0.0;
};

struct ChunkRefComponent
{
  std::uint64_t epochId = 0;
  int cellId = 0;
  int resolution = 4;
  bool dirty = false;
};

struct OreNodeComponent
{
  Geo::DepositClass deposit = Geo::DepositClass::UnenrichedHost;
  Geo::OreGrade grade = Geo::OreGrade::Trace;
  std::string itemId;
  double remainingKg = 0.0;
};

struct SpecimenComponent
{
  Geo::Specimen specimen;
  Geo::OreItem item;
};

struct SettlementComponent
{
  std::string name;
  int archetype = 0;
  int tier = 1;
  double population = 0.0;
};

/// Lightweight sparse-set Entity Component System for runtime world entities, ore nodes, specimens and settlements.
class WorldECS
{
public:
  using SystemFn = std::function<void(WorldECS&, double)>;

  Entity CreateEntity();
  void DestroyEntity(Entity e);
  bool Alive(Entity e) const;
  size_t EntityCount() const { return alive_.size(); }

  template <typename T, typename... Args>
  T& Emplace(Entity e, Args&&... args)
  {
    EnsureAlive(e);
    return PoolFor<T>().Emplace(e, std::forward<Args>(args)...);
  }

  template <typename T>
  bool Has(Entity e) const
  {
    if (!Alive(e))
      return false;
    const auto* pool = FindPool<T>();
    return pool && pool->Contains(e);
  }

  template <typename T>
  T& Get(Entity e)
  {
    EnsureAlive(e);
    auto* pool = FindPool<T>();
    if (!pool)
      throw std::out_of_range("Component pool missing");
    return pool->Get(e);
  }

  template <typename T>
  const T& Get(Entity e) const
  {
    EnsureAlive(e);
    const auto* pool = FindPool<T>();
    if (!pool)
      throw std::out_of_range("Component pool missing");
    return pool->Get(e);
  }

  template <typename T>
  void Remove(Entity e)
  {
    if (auto* pool = FindPool<T>())
      pool->Remove(e);
  }

  template <typename First, typename... Rest, typename Fn>
  void View(Fn&& fn)
  {
    auto* lead = FindPool<First>();
    if (!lead)
      return;
    const auto snapshot = lead->Entities();
    for (Entity e : snapshot)
    {
      if (!Alive(e))
        continue;
      if ((Has<Rest>(e) && ...))
        fn(e, lead->Get(e), Get<Rest>(e)...);
    }
  }

  void AddSystem(std::string name, SystemFn fn);
  void RunSystems(double dt);

private:
  struct IPool
  {
    virtual ~IPool() = default;
    virtual bool Contains(Entity e) const = 0;
    virtual void Remove(Entity e) = 0;
  };

  template <typename T>
  struct Pool final : IPool
  {
    bool Contains(Entity e) const override { return index_.contains(e); }

    template <typename... Args>
    T& Emplace(Entity e, Args&&... args)
    {
      if (const auto it = index_.find(e); it != index_.end())
      {
        data_[it->second] = T(std::forward<Args>(args)...);
        return data_[it->second];
      }
      index_[e] = data_.size();
      entities_.push_back(e);
      data_.emplace_back(std::forward<Args>(args)...);
      return data_.back();
    }

    T& Get(Entity e)
    {
      const auto it = index_.find(e);
      if (it == index_.end())
        throw std::out_of_range("Entity missing component");
      return data_[it->second];
    }

    const T& Get(Entity e) const
    {
      const auto it = index_.find(e);
      if (it == index_.end())
        throw std::out_of_range("Entity missing component");
      return data_[it->second];
    }

    void Remove(Entity e) override
    {
      const auto it = index_.find(e);
      if (it == index_.end())
        return;
      const size_t idx = it->second;
      const size_t last = data_.size() - 1;
      if (idx != last)
      {
        data_[idx] = std::move(data_[last]);
        const Entity movedEntity = entities_[last];
        entities_[idx] = movedEntity;
        index_[movedEntity] = idx;
      }
      data_.pop_back();
      entities_.pop_back();
      index_.erase(it);
    }

    const std::vector<Entity>& Entities() const { return entities_; }

  private:
    std::vector<Entity> entities_;
    std::vector<T> data_;
    std::unordered_map<Entity, size_t> index_;
  };

  template <typename T>
  Pool<T>& PoolFor()
  {
    const std::type_index key(typeid(T));
    auto it = pools_.find(key);
    if (it == pools_.end())
      it = pools_.emplace(key, std::make_unique<Pool<T>>()).first;
    return *static_cast<Pool<T>*>(it->second.get());
  }

  template <typename T>
  Pool<T>* FindPool()
  {
    const auto it = pools_.find(std::type_index(typeid(T)));
    return it != pools_.end() ? static_cast<Pool<T>*>(it->second.get()) : nullptr;
  }

  template <typename T>
  const Pool<T>* FindPool() const
  {
    const auto it = pools_.find(std::type_index(typeid(T)));
    return it != pools_.end() ? static_cast<const Pool<T>*>(it->second.get()) : nullptr;
  }

  void EnsureAlive(Entity e) const;

  Entity nextEntity_ = 1;
  std::unordered_set<Entity> alive_;
  std::unordered_map<std::type_index, std::unique_ptr<IPool>> pools_;
  std::vector<std::pair<std::string, SystemFn>> systems_;
};
} // namespace Derivia::Runtime

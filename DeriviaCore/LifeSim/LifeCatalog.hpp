#pragma once

#include "DeriviaCore/LifeSim/LifeTypes.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace Derivia::LifeSim
{

class LifeCatalog
{
public:
  LifeCatalog();

  const TraitDef& GetTrait(TraitId id) const;
  const ObjectCatalogDef* FindObject(const std::string& id) const;
  const RecipeDef* FindRecipe(const std::string& id) const;
  const CareerDef& GetCareer(CareerId id) const;
  const SocialActionDef* FindSocial(const std::string& id) const;
  const WishTemplate* FindWish(const std::string& id) const;

  const std::vector<TraitDef>& Traits() const { return traits_; }
  const std::vector<ObjectCatalogDef>& Objects() const { return objects_; }
  const std::vector<RecipeDef>& Recipes() const { return recipes_; }
  const std::vector<CareerDef>& Careers() const { return careers_; }
  const std::vector<SocialActionDef>& SocialActions() const { return socials_; }
  const std::vector<WishTemplate>& LongTermWishes() const { return long_wishes_; }
  const std::vector<WishTemplate>& ShortTermWishes() const { return short_wishes_; }

  bool ExportJson(const std::string& path) const;

private:
  void BuildTraits();
  void BuildObjects();
  void BuildRecipes();
  void BuildCareers();
  void BuildSocialActions();
  void BuildWishes();
  void RebuildIndices();

  std::vector<TraitDef> traits_;
  std::vector<ObjectCatalogDef> objects_;
  std::vector<RecipeDef> recipes_;
  std::vector<CareerDef> careers_;
  std::vector<SocialActionDef> socials_;
  std::vector<WishTemplate> long_wishes_;
  std::vector<WishTemplate> short_wishes_;

  std::unordered_map<std::string, size_t> obj_index_;
  std::unordered_map<std::string, size_t> recipe_index_;
  std::unordered_map<std::string, size_t> social_index_;
  std::unordered_map<std::string, size_t> wish_index_;
};

} // namespace Derivia::LifeSim

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace Derivia::WorldGen
{

struct WeatherConstraint
{
  double minTempC = -100.0;
  double maxTempC = 100.0;
  double minPrecipM = 0.0;
  double maxPrecipM = 20.0;
  double minElevM = -12000.0;
  double maxElevM = 15000.0;
  double maxCoastalDist = 2.0; // <= 1.0 restricts to near-coastal belt
  std::vector<std::string> allowedBiomes;
  std::vector<std::string> forbiddenBiomes;
  std::vector<std::string> allowedLandforms;
  std::vector<std::string> forbiddenLandforms;
};

struct WeatherVisualParams
{
  double windStrength = 1.0;
  double windGustiness = 0.2;
  double cloudCoverage = 0.25;
  double cloudDarkness = 0.08;
  double fogDensityMul = 1.0;
  std::array<double, 3> fogTint{ 0.56, 0.72, 0.88 };
  double sunEnergyMul = 1.0;
  double ambientEnergyMul = 1.0;
  double skyDesaturate = 0.0;
  std::string precipType = "none"; // none | rain | snow | sand | ash
  double precipIntensity = 0.0;
  double groundWetness = 0.0;
  double lightningRate = 0.0;
  double sandHaze = 0.0;
};

struct WeatherProfile
{
  std::string id;
  std::string displayName;
  std::string displayNameZh;
  std::string category = "clear";
  double baseWeight = 1.0;
  WeatherConstraint constraint{};
  WeatherVisualParams visuals{};
};

struct WeatherSiteContext
{
  double tempC = 16.0;
  double precipM = 0.95;
  double elevM = 120.0;
  double coastalDist = 0.4;
  std::string biomeId;
  std::string landformId;
};

struct WeatherCandidate
{
  std::string id;
  bool eligible = false;
  double weight = 0.0;
  std::string reason;
};

struct WeatherEvaluationResult
{
  std::vector<WeatherCandidate> candidates;
  std::string chosenId = "clear";
  double totalWeight = 0.0;
};

class WeatherCatalog
{
public:
  WeatherCatalog();

  void LoadDefaults();
  bool LoadOverlayJson(const std::string& jsonStr, std::string* outError = nullptr);
  bool RegisterProfile(const WeatherProfile& profile);

  const std::vector<WeatherProfile>& Profiles() const { return profiles_; }
  const WeatherProfile* FindProfile(const std::string& id) const;

  WeatherCandidate CheckEligibility(const WeatherProfile& profile, const WeatherSiteContext& site) const;
  WeatherEvaluationResult EvaluateSite(const WeatherSiteContext& site) const;
  std::string PickDeterministicWeather(const WeatherSiteContext& site, std::uint64_t worldSeed, int simDay, int timeBucket) const;

private:
  std::vector<WeatherProfile> profiles_;
};

} // namespace Derivia::WorldGen

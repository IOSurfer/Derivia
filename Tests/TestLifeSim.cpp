#include "DeriviaCore/LifeSim/LifeCatalog.hpp"
#include "DeriviaCore/LifeSim/LifeEngine.hpp"
#include "DeriviaCore/LifeSim/LifePolicyNet.hpp"
#include "DeriviaCore/LifeSim/LifeScorer.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>

using namespace Derivia::LifeSim;

TEST_CASE("LifeCatalog populates rich Sims-3 style registries", "[lifesim]")
{
  LifeCatalog cat;
  REQUIRE(cat.Traits().size() == 20);
  REQUIRE(cat.Objects().size() >= 30);
  REQUIRE(cat.Recipes().size() >= 16);
  REQUIRE(cat.Careers().size() == 7); // unemployed + 6 careers x 10 ranks
  REQUIRE(cat.SocialActions().size() >= 16);
  REQUIRE(cat.LongTermWishes().size() >= 12);
  REQUIRE(cat.ShortTermWishes().size() >= 28);
}

TEST_CASE("LifeEngine produces byte-deterministic replays for identical seeds", "[lifesim]")
{
  LifeEngine a(4242ULL);
  LifeEngine b(4242ULL);
  a.RunDays(12);
  b.RunDays(12);

  REQUIRE(a.Funds() == b.Funds());
  REQUIRE(a.HouseholdCount() == b.HouseholdCount());
  REQUIRE(a.Events().size() == b.Events().size());
  REQUIRE(a.Events().size() > 50);
  for (size_t i = 0; i < a.Events().size(); ++i)
  {
    REQUIRE(a.Events()[i].type == b.Events()[i].type);
    REQUIRE(a.Events()[i].tick == b.Events()[i].tick);
    REQUIRE(a.Events()[i].actor_id == b.Events()[i].actor_id);
    REQUIRE(a.Events()[i].summary == b.Events()[i].summary);
  }
}

TEST_CASE("LifeEngine maintains realistic human needs and rich emergent systems over 30 days", "[lifesim]")
{
  LifeEngine eng(201ULL);
  eng.RunDays(30);
  const auto rep = LifeScorer::EvaluateRun(eng);

  INFO(LifeScorer::FormatReport(rep));

  // Realism guardrails
  REQUIRE(rep.avg_meals_per_sim_day >= 1.2);
  REQUIRE(rep.avg_meals_per_sim_day <= 5.0);
  REQUIRE(rep.avg_sleep_hrs_per_sim_day >= 4.0);
  REQUIRE(rep.avg_sleep_hrs_per_sim_day <= 11.5);
  REQUIRE(rep.realism_multiplier >= 0.80);

  // Wishes, skills, relationships & recurrent non-basic events
  REQUIRE(rep.total_wishes_fulfilled >= 8);
  REQUIRE(rep.total_skill_levels_gained >= 8);
  REQUIRE(rep.developed_pairs >= 4);
  REQUIRE(rep.recurrent_nonbasic_types >= 10);

  // Replay JSON & Chronicle export
  const auto tmp_dir = std::filesystem::temp_directory_path();
  const auto rp = (tmp_dir / "derivia_lifesim_test_replay.json").string();
  const auto cp = (tmp_dir / "derivia_lifesim_test_chronicle.md").string();
  REQUIRE(eng.ExportReplayJson(rp));
  REQUIRE(eng.ExportChronicleMarkdown(cp));
  REQUIRE(std::filesystem::file_size(rp) > 5000);
  REQUIRE(std::filesystem::file_size(cp) > 1000);
  std::filesystem::remove(rp);
  std::filesystem::remove(cp);
}

TEST_CASE("LifePolicyNet forward pass and JSON round-trip", "[lifesim]")
{
  LifePolicyNet net;
  net.InitializeSmall(99ULL, 0.1f);
  std::array<float, LifePolicyNet::kInputDim> in{};
  in[0] = 0.5f;
  in[3] = -0.7f;
  in[7] = 0.8f;
  const auto out1 = net.Evaluate(in);
  for (float v : out1)
  {
    REQUIRE(v >= -1.0f);
    REQUIRE(v <= 1.0f);
  }

  const auto tmp_p = (std::filesystem::temp_directory_path() / "derivia_lifesim_policy_test.json").string();
  REQUIRE(net.SaveJson(tmp_p));
  LifePolicyNet loaded;
  REQUIRE(loaded.LoadJson(tmp_p));
  const auto out2 = loaded.Evaluate(in);
  for (size_t i = 0; i < out1.size(); ++i)
  {
    REQUIRE(out1[i] == Catch::Approx(out2[i]).margin(1e-5f));
  }
  std::filesystem::remove(tmp_p);
}

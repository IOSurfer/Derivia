#include "DeriviaCore/LifeSim/LifeEngine.hpp"
#include "DeriviaCore/LifeSim/LifePolicyNet.hpp"
#include "DeriviaCore/LifeSim/LifeScorer.hpp"

#include <CLI/CLI.hpp>
#include <chrono>
#include <iostream>
#include <string>
#include <vector>

using namespace Derivia::LifeSim;

namespace
{

EmergenceReport EvalSeeds(int days,
                          int seed_start,
                          int seed_count,
                          const SimConfig& cfg,
                          const LifePolicyNet* policy,
                          bool export_first,
                          const std::string& replay_out,
                          const std::string& chronicle_out)
{
  std::vector<EmergenceReport> reports;
  reports.reserve(seed_count);
  for (int i = 0; i < seed_count; ++i)
  {
    const uint64_t seed = static_cast<uint64_t>(seed_start + i);
    LifeEngine eng(seed, cfg);
    if (policy)
    {
      eng.SetPolicy(policy);
    }
    eng.RunDays(days);
    reports.push_back(LifeScorer::EvaluateRun(eng));
    if (export_first && i == 0)
    {
      if (!replay_out.empty())
      {
        eng.ExportReplayJson(replay_out);
      }
      if (!chronicle_out.empty())
      {
        eng.ExportChronicleMarkdown(chronicle_out);
      }
    }
  }
  return LifeScorer::AverageReports(reports);
}

} // namespace

int main(int argc, char** argv)
{
  CLI::App app{ "DeriviaLifeBench - Sims-3 household emergence benchmark and OpenAI-ES RL trainer" };

  std::string mode = "eval";
  int days = 30;
  int seeds = 8;
  int seed_start = 201;
  int train_seeds = 8;
  int train_seed_start = 101;
  int val_seeds = 8;
  int val_seed_start = 201;
  int iters = 60;
  int pop = 24;
  float sigma = 0.14f;
  float lr = 0.045f;
  double policy_blend = 0.60;
  std::string policy_path;
  std::string policy_out;
  std::string replay_out;
  std::string chronicle_out;
  std::string catalog_out;

  app.add_option("--mode", mode, "Mode: eval | train-rl | dump-catalog");
  app.add_option("--days", days, "Simulation duration in days");
  app.add_option("--seeds", seeds, "Number of evaluation seeds");
  app.add_option("--seed-start", seed_start, "First evaluation seed");
  app.add_option("--train-seeds", train_seeds, "Training seeds for RL");
  app.add_option("--train-seed-start", train_seed_start, "First training seed");
  app.add_option("--val-seeds", val_seeds, "Validation seeds for RL");
  app.add_option("--val-seed-start", val_seed_start, "First validation seed");
  app.add_option("--iters", iters, "OpenAI-ES iterations");
  app.add_option("--pop", pop, "OpenAI-ES population size (even)");
  app.add_option("--sigma", sigma, "OpenAI-ES noise sigma");
  app.add_option("--lr", lr, "OpenAI-ES Adam learning rate");
  app.add_option("--policy-blend", policy_blend, "Policy blend strength");
  app.add_option("--policy", policy_path, "Input policy JSON path");
  app.add_option("--policy-out", policy_out, "Output policy JSON path");
  app.add_option("--replay-out", replay_out, "Output replay JSON path (seed 0)");
  app.add_option("--chronicle-out", chronicle_out, "Output chronicle Markdown path (seed 0)");
  app.add_option("--catalog-out", catalog_out, "Output catalog JSON path");

  CLI11_PARSE(app, argc, argv);

  if (mode == "dump-catalog")
  {
    LifeCatalog cat;
    if (catalog_out.empty() || !cat.ExportJson(catalog_out))
    {
      std::cerr << "Failed to export catalog\n";
      return 1;
    }
    std::cout << "Exported catalog to " << catalog_out << "\n";
    return 0;
  }

  if (mode == "eval")
  {
    SimConfig cfg;
    cfg.policy_blend = policy_blend;
    LifePolicyNet policy;
    const LifePolicyNet* ptr = nullptr;
    if (!policy_path.empty())
    {
      if (!policy.LoadJson(policy_path))
      {
        std::cerr << "Failed to load policy from " << policy_path << "\n";
        return 1;
      }
      cfg.use_policy_net = true;
      ptr = &policy;
    }
    const auto t0 = std::chrono::steady_clock::now();
    const auto rep = EvalSeeds(days, seed_start, seeds, cfg, ptr, true, replay_out, chronicle_out);
    const auto t1 = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::cout << LifeScorer::FormatReport(rep);
    std::cout << "  Seeds: " << seeds << " [" << seed_start << ".." << (seed_start + seeds - 1) << "], Wall time: " << ms << " ms\n";
    return 0;
  }

  if (mode == "train-rl")
  {
    SimConfig cfg;
    cfg.use_policy_net = true;
    cfg.policy_blend = policy_blend;

    LifePolicyNet policy;
    policy.InitializeSmall(20261225ULL, 0.04f);

    PolicyTrainConfig tcfg;
    tcfg.iterations = iters;
    tcfg.population = pop;
    tcfg.sigma = sigma;
    tcfg.learning_rate = lr;

    auto eval_train = [&](const LifePolicyNet& p) -> double { return EvalSeeds(days, train_seed_start, train_seeds, cfg, &p, false, "", "").composite_score; };
    auto eval_val = [&](const LifePolicyNet& p) -> double { return EvalSeeds(days, val_seed_start, val_seeds, cfg, &p, false, "", "").composite_score; };

    const auto t0 = std::chrono::steady_clock::now();
    const auto sum = LifePolicyNet::TrainOpenAIES(policy, eval_train, eval_val, tcfg);
    const auto t1 = std::chrono::steady_clock::now();
    const double sec = std::chrono::duration<double>(t1 - t0).count();

    std::cout << "=== OpenAI-ES Training Complete (" << sec << " s) ===\n";
    std::cout << "  Initial Train: " << sum.initial_train_score << " -> Best Train: " << sum.best_train_score << "\n";
    std::cout << "  Initial Val  : " << sum.initial_val_score << " -> Best Val  : " << sum.best_val_score << " (iter " << sum.best_iteration << ")\n";

    if (!policy_out.empty())
    {
      if (!policy.SaveJson(policy_out))
      {
        std::cerr << "Failed to save policy to " << policy_out << "\n";
        return 1;
      }
      std::cout << "  Saved policy -> " << policy_out << "\n";
    }

    const auto final_rep = EvalSeeds(days, val_seed_start, val_seeds, cfg, &policy, true, replay_out, chronicle_out);
    std::cout << LifeScorer::FormatReport(final_rep);
    return 0;
  }

  std::cerr << "Unknown mode: " << mode << "\n";
  return 1;
}

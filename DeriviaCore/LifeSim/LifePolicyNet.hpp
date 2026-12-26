#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Derivia::LifeSim
{

struct PolicyTrainConfig
{
  int iterations = 60;
  int population = 24;
  float sigma = 0.14f;
  float learning_rate = 0.045f;
  float l2_decay = 0.002f;
  uint64_t seed = 20261225ULL;
};

struct PolicyTrainSummary
{
  double initial_train_score = 0.0;
  double best_train_score = 0.0;
  double initial_val_score = 0.0;
  double best_val_score = 0.0;
  int best_iteration = 0;
  std::vector<double> train_history;
  std::vector<double> val_history;
};

class LifePolicyNet
{
public:
  static constexpr int kInputDim = 16;
  static constexpr int kHiddenDim = 24;
  static constexpr int kOutputDim = 8;
  static constexpr int kParamCount = kInputDim * kHiddenDim + kHiddenDim + kHiddenDim * kOutputDim + kOutputDim; // 608

  LifePolicyNet();

  void ResetZero();
  void InitializeSmall(uint64_t seed, float scale = 0.08f);

  std::array<float, kOutputDim> Evaluate(const std::array<float, kInputDim>& input) const;

  const std::array<float, kParamCount>& Params() const { return params_; }
  std::array<float, kParamCount>& MutableParams() { return params_; }

  bool SaveJson(const std::string& path) const;
  bool LoadJson(const std::string& path);

  using EvalFn = std::function<double(const LifePolicyNet&)>;
  static PolicyTrainSummary TrainOpenAIES(LifePolicyNet& policy, const EvalFn& eval_train, const EvalFn& eval_val, const PolicyTrainConfig& cfg);

private:
  std::array<float, kParamCount> params_{};
};

} // namespace Derivia::LifeSim

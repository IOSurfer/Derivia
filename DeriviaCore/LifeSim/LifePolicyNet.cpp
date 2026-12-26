#include "DeriviaCore/LifeSim/LifePolicyNet.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numeric>
#include <random>

namespace Derivia::LifeSim
{

LifePolicyNet::LifePolicyNet()
{
  ResetZero();
}

void LifePolicyNet::ResetZero()
{
  params_.fill(0.0f);
}

void LifePolicyNet::InitializeSmall(uint64_t seed, float scale)
{
  std::mt19937_64 rng(seed);
  std::normal_distribution<float> dist(0.0f, scale);
  for (float& p : params_)
  {
    p = dist(rng);
  }
}

std::array<float, LifePolicyNet::kOutputDim> LifePolicyNet::Evaluate(const std::array<float, kInputDim>& input) const
{
  std::array<float, kHiddenDim> h{};
  int offset = 0;
  for (int j = 0; j < kHiddenDim; ++j)
  {
    float sum = 0.0f;
    for (int i = 0; i < kInputDim; ++i)
    {
      sum += input[i] * params_[offset++];
    }
    h[j] = sum;
  }
  for (int j = 0; j < kHiddenDim; ++j)
  {
    h[j] = std::tanh(h[j] + params_[offset++]);
  }

  std::array<float, kOutputDim> out{};
  for (int k = 0; k < kOutputDim; ++k)
  {
    float sum = 0.0f;
    for (int j = 0; j < kHiddenDim; ++j)
    {
      sum += h[j] * params_[offset++];
    }
    out[k] = sum;
  }
  for (int k = 0; k < kOutputDim; ++k)
  {
    out[k] = std::tanh(out[k] + params_[offset++]);
  }
  return out;
}

bool LifePolicyNet::SaveJson(const std::string& path) const
{
  nlohmann::json j;
  j["architecture"] = { kInputDim, kHiddenDim, kOutputDim };
  j["param_count"] = kParamCount;
  j["params"] = params_;
  std::ofstream out(path);
  if (!out)
  {
    return false;
  }
  out << j.dump(2);
  return true;
}

bool LifePolicyNet::LoadJson(const std::string& path)
{
  std::ifstream in(path);
  if (!in)
  {
    return false;
  }
  nlohmann::json j;
  try
  {
    in >> j;
    const auto& arr = j.at("params");
    if (!arr.is_array() || static_cast<int>(arr.size()) != kParamCount)
    {
      return false;
    }
    for (int i = 0; i < kParamCount; ++i)
    {
      params_[i] = arr[i].get<float>();
    }
    return true;
  }
  catch (...)
  {
    return false;
  }
}

PolicyTrainSummary LifePolicyNet::TrainOpenAIES(LifePolicyNet& policy, const EvalFn& eval_train, const EvalFn& eval_val, const PolicyTrainConfig& cfg)
{
  PolicyTrainSummary summary;
  summary.initial_train_score = eval_train(policy);
  summary.initial_val_score = eval_val(policy);
  summary.best_train_score = summary.initial_train_score;
  summary.best_val_score = summary.initial_val_score;

  LifePolicyNet best_policy = policy;
  std::mt19937_64 rng(cfg.seed);
  std::normal_distribution<float> gauss(0.0f, 1.0f);

  const int pop = std::max(4, cfg.population + (cfg.population % 2));
  const int half = pop / 2;

  std::array<float, kParamCount> m{};
  std::array<float, kParamCount> v{};
  constexpr float beta1 = 0.9f;
  constexpr float beta2 = 0.999f;
  constexpr float eps_adam = 1e-8f;

  for (int iter = 1; iter <= cfg.iterations; ++iter)
  {
    std::vector<std::array<float, kParamCount>> noises(half);
    std::vector<double> rewards(pop, 0.0);

    for (int p = 0; p < half; ++p)
    {
      for (int i = 0; i < kParamCount; ++i)
      {
        noises[p][i] = gauss(rng);
      }

      LifePolicyNet cand_pos = policy;
      LifePolicyNet cand_neg = policy;
      for (int i = 0; i < kParamCount; ++i)
      {
        cand_pos.MutableParams()[i] += cfg.sigma * noises[p][i];
        cand_neg.MutableParams()[i] -= cfg.sigma * noises[p][i];
      }
      rewards[2 * p] = eval_train(cand_pos);
      rewards[2 * p + 1] = eval_train(cand_neg);
    }

    std::vector<int> order(pop);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return rewards[a] < rewards[b]; });
    std::vector<float> shaped(pop, 0.0f);
    for (int rank = 0; rank < pop; ++rank)
    {
      shaped[order[rank]] = (static_cast<float>(rank) / static_cast<float>(pop - 1)) - 0.5f;
    }

    std::array<float, kParamCount> grad{};
    grad.fill(0.0f);
    const float norm = 1.0f / (static_cast<float>(pop) * cfg.sigma);
    for (int p = 0; p < half; ++p)
    {
      const float diff = shaped[2 * p] - shaped[2 * p + 1];
      for (int i = 0; i < kParamCount; ++i)
      {
        grad[i] += diff * noises[p][i] * norm;
      }
    }

    const float b1_corr = 1.0f - std::pow(beta1, static_cast<float>(iter));
    const float b2_corr = 1.0f - std::pow(beta2, static_cast<float>(iter));
    for (int i = 0; i < kParamCount; ++i)
    {
      const float g = grad[i] - cfg.l2_decay * policy.MutableParams()[i];
      m[i] = beta1 * m[i] + (1.0f - beta1) * g;
      v[i] = beta2 * v[i] + (1.0f - beta2) * g * g;
      const float m_hat = m[i] / b1_corr;
      const float v_hat = v[i] / b2_corr;
      policy.MutableParams()[i] += cfg.learning_rate * m_hat / (std::sqrt(v_hat) + eps_adam);
      policy.MutableParams()[i] = std::clamp(policy.MutableParams()[i], -2.5f, 2.5f);
    }

    const double tr = eval_train(policy);
    const double va = eval_val(policy);
    summary.train_history.push_back(tr);
    summary.val_history.push_back(va);
    if (va > summary.best_val_score || (std::abs(va - summary.best_val_score) < 1e-6 && tr > summary.best_train_score))
    {
      summary.best_val_score = va;
      summary.best_train_score = tr;
      summary.best_iteration = iter;
      best_policy = policy;
    }
  }

  policy = best_policy;
  return summary;
}

} // namespace Derivia::LifeSim

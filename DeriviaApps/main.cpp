#include "DeriviaCore/Reflection/Reflection.hpp"

#include <CLI/CLI.hpp>
#include <Eigen/Dense>
#include <fmt/core.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef DERIVIA_HAS_CGAL
# include <CGAL/Exact_predicates_inexact_constructions_kernel.h>
#endif

#ifdef DERIVIA_HAS_LIBIGL
# include <igl/doublearea.h>
#endif

#ifdef DERIVIA_HAS_CERES
# include <ceres/ceres.h>
#endif

#ifdef DERIVIA_HAS_ASSIMP
# include <assimp/Importer.hpp>
# include <assimp/version.h>
#endif

#ifdef DERIVIA_HAS_PYTHON
# include <pybind11/embed.h>
#endif

#ifdef DERIVIA_HAS_GUI
# include <GLFW/glfw3.h>
# include <backends/imgui_impl_glfw.h>
# include <backends/imgui_impl_opengl3.h>
# include <imgui.h>
#endif

namespace
{
struct SmokeProbe
{
  double scale = 1.0;
};

void CheckReflection(std::vector<std::string>& checked)
{
  DERIVIA_REGISTER_TYPE(SmokeProbe)
  DERIVIA_REGISTER_FIELD(SmokeProbe, scale);

  entt::meta_any instance{ SmokeProbe{ 2.0 } };
  auto type = entt::resolve<SmokeProbe>(Derivia::Reflection::Context());
  auto field = type.data(entt::hashed_string{ "scale" });
  if (!type || !field || !field.set(instance, 4.0) || instance.cast<SmokeProbe&>().scale != 4.0)
    throw std::runtime_error("EnTT reflection check failed");
  checked.emplace_back("EnTT");
}

void CheckEigen(std::vector<std::string>& checked)
{
  Eigen::Vector3d a(1.0, 2.0, 3.0);
  Eigen::Vector3d b(4.0, 5.0, 6.0);
  if (std::abs(a.dot(b) - 32.0) > 1e-12)
    throw std::runtime_error("Eigen dot product check failed");
  checked.emplace_back("Eigen");
}

void CheckJson(std::vector<std::string>& checked)
{
  nlohmann::json payload = { { "project", "Derivia" }, { "standard", 20 } };
  auto roundTrip = nlohmann::json::parse(payload.dump());
  if (roundTrip.at("project") != "Derivia" || roundTrip.at("standard") != 20)
    throw std::runtime_error("nlohmann_json round-trip check failed");
  checked.emplace_back("nlohmann_json");
}

#ifdef DERIVIA_HAS_CGAL
void CheckCgal(std::vector<std::string>& checked)
{
  using Kernel = CGAL::Exact_predicates_inexact_constructions_kernel;
  if (CGAL::squared_distance(Kernel::Point_2(0, 0), Kernel::Point_2(3, 4)) != 25)
    throw std::runtime_error("CGAL geometry check failed");
  checked.emplace_back("CGAL");
}
#endif

#ifdef DERIVIA_HAS_LIBIGL
void CheckLibigl(std::vector<std::string>& checked)
{
  Eigen::MatrixXd vertices(3, 3);
  vertices << 0, 0, 0, 1, 0, 0, 0, 1, 0;
  Eigen::MatrixXi faces(1, 3);
  faces << 0, 1, 2;
  Eigen::VectorXd doubleArea;
  igl::doublearea(vertices, faces, doubleArea);
  if (std::abs(doubleArea(0) - 1.0) > 1e-12)
    throw std::runtime_error("libigl area check failed");
  checked.emplace_back("libigl");
}
#endif

#ifdef DERIVIA_HAS_CERES
struct LinearResidual
{
  template <typename T>
  bool operator()(const T* const x, T* residual) const
  {
    residual[0] = x[0] - T(5.0);
    return true;
  }
};

void CheckCeres(std::vector<std::string>& checked)
{
  double x = 0.0;
  ceres::Problem problem;
  problem.AddResidualBlock(new ceres::AutoDiffCostFunction<LinearResidual, 1, 1>(new LinearResidual()), nullptr, &x);
  ceres::Solver::Options options;
  options.minimizer_progress_to_stdout = false;
  ceres::Solver::Summary summary;
  ceres::Solve(options, &problem, &summary);
  if (!summary.IsSolutionUsable() || std::abs(x - 5.0) > 1e-6)
    throw std::runtime_error("Ceres solver check failed");
  checked.emplace_back("Ceres");
}
#endif

#ifdef DERIVIA_HAS_ASSIMP
void CheckAssimp(std::vector<std::string>& checked)
{
  Assimp::Importer importer;
  if (aiGetVersionMajor() == 0 && aiGetVersionMinor() == 0)
    throw std::runtime_error("Assimp version check failed");
  checked.emplace_back("Assimp");
}
#endif

#ifdef DERIVIA_HAS_PYTHON
void CheckPython(std::vector<std::string>& checked)
{
  pybind11::scoped_interpreter guard{};
  if (pybind11::eval("2 + 2").cast<int>() != 4)
    throw std::runtime_error("pybind11 check failed");
  checked.emplace_back("pybind11");
}
#endif

#ifdef DERIVIA_HAS_GUI
void CheckGui(std::vector<std::string>& checked)
{
  if (!glfwInit())
    return;

  GLFWwindow* window = glfwCreateWindow(320, 240, "Derivia Smoke Check", nullptr, nullptr);
  if (!window)
  {
    glfwTerminate();
    return;
  }

  glfwMakeContextCurrent(window);
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui_ImplGlfw_InitForOpenGL(window, true);
  ImGui_ImplOpenGL3_Init("#version 130");

  glfwPollEvents();
  ImGui_ImplOpenGL3_NewFrame();
  ImGui_ImplGlfw_NewFrame();
  ImGui::NewFrame();
  ImGui::Render();
  glfwSwapBuffers(window);

  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImGui::DestroyContext();
  glfwDestroyWindow(window);
  glfwTerminate();
  checked.emplace_back("ImGui/GLFW");
}
#endif
} // namespace

int main(int argc, char** argv)
{
  CLI::App app{ "Derivia superbuild dependency smoke check" };
  bool headless = false;
  app.add_flag("--headless", headless, "Skip the optional GLFW/ImGui context check");
  CLI11_PARSE(app, argc, argv);

  try
  {
    std::vector<std::string> checked;
    CheckReflection(checked);
    CheckEigen(checked);
    CheckJson(checked);

#ifdef DERIVIA_HAS_CGAL
    CheckCgal(checked);
#endif
#ifdef DERIVIA_HAS_LIBIGL
    CheckLibigl(checked);
#endif
#ifdef DERIVIA_HAS_CERES
    CheckCeres(checked);
#endif
#ifdef DERIVIA_HAS_ASSIMP
    CheckAssimp(checked);
#endif
#ifdef DERIVIA_HAS_PYTHON
    CheckPython(checked);
#endif
#ifdef DERIVIA_HAS_GUI
    if (!headless)
      CheckGui(checked);
#endif

    fmt::print("DeriviaSmokeTest verified:");
    for (const auto& name : checked)
      fmt::print(" {}", name);
    fmt::print("\n");
    return 0;
  }
  catch (const std::exception& e)
  {
    fmt::print(stderr, "DeriviaSmokeTest failed: {}\n", e.what());
    return 1;
  }
}

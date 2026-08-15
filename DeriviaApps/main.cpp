#include "DeriviaCore/Reflection/Reflection.hpp"

#include <CLI/CLI.hpp>
#include <Eigen/Dense>
#include <fmt/core.h>
#include <nlohmann/json.hpp>

#ifdef DERIVIA_HAS_CGAL
#include <CGAL/Exact_predicates_inexact_constructions_kernel.h>
#endif

#ifdef DERIVIA_HAS_LIBIGL
#include <igl/doublearea.h>
#endif

#ifdef DERIVIA_HAS_CERES
#include <ceres/ceres.h>
#endif

#ifdef DERIVIA_HAS_ASSIMP
#include <assimp/Importer.hpp>
#include <assimp/version.h>
#endif

#ifdef DERIVIA_HAS_PYTHON
#include <pybind11/embed.h>
#endif

#ifdef DERIVIA_HAS_GUI
#include <GLFW/glfw3.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>
#include <imgui.h>
#endif

namespace
{
    struct DemoComponent
    {
        float value = 0.0f;
    };

    void RegisterDemoReflection()
    {
        DERIVIA_REGISTER_TYPE(DemoComponent)
        DERIVIA_REGISTER_FIELD(DemoComponent, value);
    }

    void RunReflectionDemo()
    {
        RegisterDemoReflection();

        DemoComponent demo{3.14f};
        entt::meta_any instance{demo};
        auto type = entt::resolve<DemoComponent>(Derivia::Reflection::Context());
        auto field = type.data(entt::hashed_string{"value"});

        fmt::print("[EnTT] DemoComponent.value (before) = {}\n", field.get(instance).cast<float>());
        field.set(instance, 42.0f);
        fmt::print("[EnTT] DemoComponent.value (after)  = {}\n", instance.cast<DemoComponent&>().value);
    }

    void RunEigenDemo()
    {
        Eigen::Vector3d a(1.0, 2.0, 3.0);
        Eigen::Vector3d b(4.0, 5.0, 6.0);
        fmt::print("[Eigen] dot(a, b) = {}\n", a.dot(b));
    }

    void RunJsonDemo()
    {
        nlohmann::json j;
        j["engine"] = "Derivia";
        j["cxx_standard"] = 20;
        fmt::print("[nlohmann_json] {}\n", j.dump());
    }

#ifdef DERIVIA_HAS_CGAL
    void RunCgalDemo()
    {
        using Kernel = CGAL::Exact_predicates_inexact_constructions_kernel;
        Kernel::Point_2 p(0, 0);
        Kernel::Point_2 q(3, 4);
        fmt::print("[CGAL] squared_distance(p, q) = {}\n", CGAL::squared_distance(p, q));
    }
#endif

#ifdef DERIVIA_HAS_LIBIGL
    void RunLibiglDemo()
    {
        Eigen::MatrixXd V(3, 3);
        V << 0, 0, 0, 1, 0, 0, 0, 1, 0;
        Eigen::MatrixXi F(1, 3);
        F << 0, 1, 2;
        Eigen::VectorXd doubleArea;
        igl::doublearea(V, F, doubleArea);
        fmt::print("[libigl] triangle double-area = {}\n", doubleArea(0));
    }
#endif

#ifdef DERIVIA_HAS_CERES
    struct SquareResidual
    {
        template <typename T>
        bool operator()(const T* const x, T* residual) const
        {
            residual[0] = x[0] - T(5.0);
            return true;
        }
    };

    void RunCeresDemo()
    {
        double x = 0.0;
        ceres::Problem problem;
        problem.AddResidualBlock(
            new ceres::AutoDiffCostFunction<SquareResidual, 1, 1>(new SquareResidual()), nullptr, &x);

        ceres::Solver::Options options;
        options.minimizer_progress_to_stdout = false;
        ceres::Solver::Summary summary;
        ceres::Solve(options, &problem, &summary);
        fmt::print("[Ceres] solved x = {} (expected 5)\n", x);
    }
#endif

#ifdef DERIVIA_HAS_ASSIMP
    void RunAssimpDemo()
    {
        Assimp::Importer importer;
        fmt::print("[Assimp] version {}.{}.{}\n", aiGetVersionMajor(), aiGetVersionMinor(),
            aiGetVersionRevision());
    }
#endif

#ifdef DERIVIA_HAS_PYTHON
    void RunPythonDemo()
    {
        pybind11::scoped_interpreter guard{};
        pybind11::exec("print('[pybind11] embedded python says 1 + 1 =', 1 + 1)");
    }
#endif

#ifdef DERIVIA_HAS_GUI
    void RunGuiDemo()
    {
        if (!glfwInit())
        {
            fmt::print("[imgui] glfwInit failed, skipping GUI demo\n");
            return;
        }

        GLFWwindow* window = glfwCreateWindow(640, 480, "Derivia Smoke Test", nullptr, nullptr);
        if (!window)
        {
            fmt::print("[imgui] glfwCreateWindow failed, skipping GUI demo\n");
            glfwTerminate();
            return;
        }

        glfwMakeContextCurrent(window);
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGui_ImplGlfw_InitForOpenGL(window, true);
        ImGui_ImplOpenGL3_Init("#version 130");

        for (int frame = 0; frame < 3 && !glfwWindowShouldClose(window); ++frame)
        {
            glfwPollEvents();
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            ImGui::Begin("Derivia");
            ImGui::Text("Smoke test frame %d", frame);
            ImGui::End();
            ImGui::Render();
            glfwSwapBuffers(window);
        }

        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        glfwDestroyWindow(window);
        glfwTerminate();
        fmt::print("[imgui] opened and closed a GLFW/OpenGL3 window\n");
    }
#endif
}

int main(int argc, char** argv)
{
    CLI::App app{"Derivia superbuild smoke test"};
    bool headless = false;
    app.add_flag("--headless", headless, "Skip the imgui/GLFW window demo");
    CLI11_PARSE(app, argc, argv);

    fmt::print("Derivia smoke test starting\n");

    RunReflectionDemo();
    RunEigenDemo();
    RunJsonDemo();

#ifdef DERIVIA_HAS_CGAL
    RunCgalDemo();
#endif
#ifdef DERIVIA_HAS_LIBIGL
    RunLibiglDemo();
#endif
#ifdef DERIVIA_HAS_CERES
    RunCeresDemo();
#endif
#ifdef DERIVIA_HAS_ASSIMP
    RunAssimpDemo();
#endif
#ifdef DERIVIA_HAS_PYTHON
    RunPythonDemo();
#endif
#ifdef DERIVIA_HAS_GUI
    if (!headless)
    {
        RunGuiDemo();
    }
#endif

    fmt::print("Derivia smoke test finished\n");
    return 0;
}

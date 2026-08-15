#include "DeriviaCore/Reflection/Reflection.hpp"

#include <catch2/catch_test_macros.hpp>

namespace
{
    struct Point2D
    {
        float x = 0.0f;
        float y = 0.0f;
    };
}

TEST_CASE("EnTT meta reflection round-trips a field by name", "[reflection]")
{
    DERIVIA_REGISTER_TYPE(Point2D)
    DERIVIA_REGISTER_FIELD(Point2D, x)
    DERIVIA_REGISTER_FIELD(Point2D, y);

    Point2D point{1.0f, 2.0f};
    entt::meta_any instance{point};
    auto type = entt::resolve<Point2D>(Derivia::Reflection::Context());

    REQUIRE(type.data(entt::hashed_string{"x"}).get(instance).cast<float>() == 1.0f);

    type.data(entt::hashed_string{"y"}).set(instance, 9.0f);
    REQUIRE(instance.cast<Point2D&>().y == 9.0f);
}

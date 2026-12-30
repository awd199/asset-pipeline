#include "check.hpp"

void testGeometry();
void testGLB();
void testOFF();
void testCLI(const std::filesystem::path& examples);
void testPreview(const std::filesystem::path& examples);
void testOpenSCAD();

void testProject() {
    using namespace asset;
    rejects([] { readProject(R"({"color":1,"color":2})"); }, "Duplicate JSON key");
    rejects([] { readProject(R"({"name":1,"\u006eame":2})"); }, "Duplicate JSON key");
    CHECK(readProject(R"({"a":[{"k":1},{"k":2}]})")["a"][1]["k"] == 2);
    CHECK(readProject("\xef\xbb\xbf{\"x\":1}")["x"] == 1);
    rejects([] { readProject(std::string("{}\0x", 4)); }, "NUL");
    std::string large;
    while (large.size() <= maxInputBytes) large += "€";
    rejects([&] { readProject(large); }, "16 MiB");
    std::string text = R"("[{}]")";
    for (int i = 0; i < 10; ++i) text = "{\"items\":[" + text + "]}";
    CHECK(readProject(text).is_object());
    rejects([&] { readProject("[" + text + "]"); }, "20 levels");
    rejects([&] { readProject("{\"x\":" + text + "}"); }, "20 levels");
    CHECK(nameFromFile("Nuts & bolts.off") == "Nuts bolts");
    CHECK(nameFromFile("parts/Gear   (left).scad") == "Gear (left)");
    CHECK(nameFromFile("&&.off") == "Imported model");
    CHECK(nameFromFile("prototype.off") == "Imported model");
    CHECK(validName("Pé esquerdo 02") && validName("道路") && !validName("base🪔"));
    CHECK(validName(std::string(80, 'A')) && !validName(std::string(81, 'A')));
}

int main(int argc, char** argv) try {
    CHECK(argc >= 2);
    std::string_view suite(argv[1]);
    if (suite == "geometry") testGeometry();
    else if (suite == "glb") testGLB();
    else if (suite == "off") testOFF();
    else if (suite == "project") testProject();
    else if (suite == "openscad") testOpenSCAD();
    else if (argc == 3 && suite == "cli") testCLI(std::filesystem::path(argv[2]) / "examples");
    else if (argc == 3 && suite == "preview") testPreview(std::filesystem::path(argv[2]) / "examples");
    else throw std::runtime_error("Unknown test suite");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}

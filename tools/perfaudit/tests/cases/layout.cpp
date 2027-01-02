#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct Body {  // finds: hot-and-cold-together
    double at = 0;
    double speed = 0;
    std::string name;
    std::string note;
    std::array<double, 16> history{};
};

struct Dense {
    std::array<double, 8> values{};
    double scale = 1;
};

struct Gappy {  // finds: padding
    bool a = false;
    double b = 0;
    bool c = false;
    double d = 0;
    bool e = false;
};

void move(Body& body, double seconds) { body.at += body.speed * seconds; }

void step(std::vector<Body>& bodies, int times) {
    for (int t = 0; t < times; ++t) {
        for (Body& body : bodies) {
            move(body, 0.1);
        }
    }
}

double wholeIsUsed(const std::vector<Dense>& all, int times) {
    double sum = 0;
    for (int t = 0; t < times; ++t) {
        for (const Dense& dense : all) {
            sum += dense.values[static_cast<std::size_t>(t) % 8] * dense.scale;
        }
    }
    return sum;
}

double gaps(const std::vector<Gappy>& all, int times) {
    double sum = 0;
    for (int t = 0; t < times; ++t) {
        for (const Gappy& g : all) {
            sum += g.a || g.c || g.e ? g.b : g.d;
        }
    }
    return sum;
}

double scattered(const std::vector<uint32_t>& corners, const std::vector<double>& x, const std::vector<double>& y,
                 const std::vector<double>& z) {
    double sum = 0;
    for (const uint32_t corner : corners) {
        sum += x[corner] * y[corner] * z[corner];  // finds: apart-but-used-together
    }
    return sum;
}

double inOrder(const std::vector<double>& x, const std::vector<double>& y, const std::vector<double>& z) {
    double sum = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        sum += x[i] * y[i] * z[i];
    }
    return sum;
}

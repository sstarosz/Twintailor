// A line with "finds: rule" must be found by that rule, and nothing else may be found in this folder.
#include <algorithm>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

struct Point {
    double x = 0;
    double y = 0;
};

double lengthOf(const std::vector<Point>& line) {
    double sum = 0;
    for (std::size_t i = 1; i < line.size(); ++i) {
        sum += line[i].x - line[i - 1].x;
    }
    return sum;
}

double cheap(const std::vector<Point>& line) { return line.front().x; }

struct Shape {
    std::vector<Point> m_points;
    double area() const {
        double sum = 0;
        for (const Point& p : m_points) {
            sum += p.x * p.y;
        }
        return sum;
    }
    void grow(double by) { m_points.front().x += by; }
};

double twice(const Shape& shape) {
    if (shape.area() > 1) {  // finds: repeated-call
        return shape.area();
    }
    return 0;
}

double twiceButChanged(Shape& shape) {
    const double before = shape.area();
    shape.grow(2);
    return shape.area() - before;
}

double eitherOr(const Shape& shape, bool first) {
    if (first) {
        return shape.area() + 1;
    } else {
        return shape.area() + 2;
    }
}

double cheapTwice(const std::vector<Point>& line) { return cheap(line) + cheap(line); }

double unchanging(const std::vector<Point>& line, const std::vector<double>& at) {
    double sum = 0;
    for (const double a : at) {
        sum += a / lengthOf(line);  // finds: unchanging-call-in-loop
    }
    return sum;
}

double changing(std::vector<Point>& line, const std::vector<double>& at) {
    double sum = 0;
    for (const double a : at) {
        sum += a / lengthOf(line);
        line.push_back({a, a});
    }
    return sum;
}

double changedThroughAReference(std::vector<Point>& line, const std::vector<double>& at) {
    double sum = 0;
    Point& first = line.front();
    for (const double a : at) {
        sum += a / lengthOf(line);
        first.x = a;
    }
    return sum;
}

double ofEachItem(const std::vector<Shape>& shapes) {
    double sum = 0;
    for (const Shape& shape : shapes) {
        sum += shape.area();
    }
    return sum;
}

int lookedUpTwice(const std::map<std::string, int>& ages, const std::string& name) {
    if (ages.contains(name)) {  // finds: repeated-lookup
        return ages.at(name);
    }
    return 0;
}

int lookedUpOnce(const std::map<std::string, int>& ages, const std::string& name) {
    const auto found = ages.find(name);
    return found == ages.end() ? 0 : found->second;
}

int lookedUpAgainAfterAChange(std::map<std::string, int>& ages, const std::string& name) {
    const int before = ages.count(name) ? 1 : 0;  // finds: clang-tidy:readability-container-contains
    ages.clear();
    return before + static_cast<int>(ages.count(name));
}

struct Extent {
    double low = 0;
    double high = 0;
};

Extent passAfterPass(const std::vector<Point>& points) {
    Extent e;
    for (const Point& p : points) {  // finds: repeated-pass
        e.low = std::min(e.low, p.x);
    }
    for (const Point& p : points) {
        e.high = std::max(e.high, p.x);
    }
    return e;
}

Extent onePass(const std::vector<Point>& points) {
    Extent e;
    for (const Point& p : points) {
        e.low = std::min(e.low, p.x);
        e.high = std::max(e.high, p.x);
    }
    return e;
}

double passesOverTwoThings(const std::vector<Point>& a, const std::vector<Point>& b) {
    double sum = 0;
    for (const Point& p : a) {
        sum += p.x;
    }
    for (const Point& p : b) {
        sum += p.x;
    }
    return sum;
}

int closePairs(const std::vector<Point>& points) {
    int count = 0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        for (std::size_t j = i + 1; j < points.size(); ++j) {  // finds: all-pairs
            count += points[i].x == points[j].x ? 1 : 0;
        }
    }
    return count;
}

double positives(const std::vector<double>& values) {
    std::vector<double> kept;  // finds: list-read-once
    for (const double v : values) {
        if (v > 0) {
            kept.push_back(v);
        }
    }
    double sum = 0;
    for (const double k : kept) {
        sum += k;
    }
    return sum;
}

std::vector<double> positivesGivenBack(const std::vector<double>& values) {
    std::vector<double> kept;
    kept.reserve(values.size());
    for (const double v : values) {
        if (v > 0) {
            kept.push_back(v);
        }
    }
    for (double& k : kept) {
        k *= 2;
    }
    return kept;
}

double ofEachNamedPart(const std::vector<std::pair<Shape, double>>& shapes) {
    double sum = 0;
    for (const auto& [shape, by] : shapes) {
        sum += shape.area() * by;
    }
    return sum;
}

double untilTheFirst(const std::vector<Point>& line, const std::vector<double>& at) {
    for (const double a : at) {
        if (a > 0) {
            return a / lengthOf(line);
        }
    }
    return 0;
}

double spread(const std::vector<Point>& points) {
    double sum = 0;
    for (const Point& p : points) {
        sum += p.x;
    }
    double away = 0;
    for (const Point& p : points) {
        away += p.x - sum / 2;
    }
    return away;
}

double upToAShare(const std::vector<Point>& points, double share) {
    double total = 0;
    for (const Point& p : points) {
        total += p.x;
    }
    double left = total * share;
    double y = 0;
    for (const Point& p : points) {
        left -= p.x;
        y = left > 0 ? p.y : y;
    }
    return y;
}

double onlyIfAllAreGood(const std::vector<Point>& points) {
    for (const Point& p : points) {
        if (p.x < 0) {
            return 0;
        }
    }
    double sum = 0;
    for (const Point& p : points) {
        sum += p.y;
    }
    return sum;
}

void itemByItem(const std::vector<Point>& points, std::vector<double>& half, std::vector<double>& whole) {
    for (std::size_t i = 0; i < points.size(); ++i) {  // finds: repeated-pass
        half[i] = points[i].x / 2;
    }
    for (std::size_t i = 0; i < points.size(); ++i) {
        whole[i] = half[i] * 2;
    }
}

void withTheNextItem(const std::vector<Point>& points, std::vector<double>& half, std::vector<double>& whole) {
    for (std::size_t i = 0; i < points.size(); ++i) {
        half[i] = points[i].x / 2;
    }
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        whole[i] = half[i + 1] * 2;
    }
}

class Reader {
public:
    int count() {
        int sum = 0;
        while (m_at < m_text.size() && m_text[m_at] != ' ') {
            sum = sum * 10 + m_text[m_at++];
        }
        return sum;
    }

private:
    std::string m_text;
    std::size_t m_at = 0;
};

int readsOn(Reader& reader) {
    const int first = reader.count();
    return first + reader.count();
}

void putBackAfterwards(std::vector<Point>& points, Shape& shape) {
    std::vector<double> before;
    before.reserve(points.size());
    for (const Point& p : points) {
        before.push_back(p.x);
    }
    shape.grow(2);
    for (const double b : before) {
        shape.grow(b);
    }
}

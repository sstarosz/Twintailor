#include <algorithm>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct Item {
    int id = 0;
    double weight = 0;
};

int searched(const std::vector<Item>& items, const std::vector<int>& wanted) {
    int count = 0;
    for (const int id : wanted) {
        const auto found = std::ranges::find(items, id, &Item::id);  // finds: search-in-loop
        count += found != items.end() ? 1 : 0;
    }
    return count;
}

int searchedTheOldWay(const std::vector<int>& items, const std::vector<int>& wanted) {
    int count = 0;
    for (const int id : wanted) {
        if (std::find(items.begin(), items.end(), id) != items.end()) {  // finds: search-in-loop
            ++count;
        }
    }
    return count;
}

class Store {
public:
    const Item* item(int id) const {
        for (const Item& i : m_items) {
            if (i.id == id) {
                return &i;
            }
        }
        return nullptr;
    }
    std::vector<Item> items() const { return m_items; }  // finds: copy-returned
    const std::vector<Item>& all() const { return m_items; }

private:
    std::vector<Item> m_items;
};

const Item* throughAnother(const Store& store, int id) { return store.item(id); }

double searchedInACall(const Store& store, const std::vector<int>& wanted) {
    double sum = 0;
    for (const int id : wanted) {
        if (const Item* item = throughAnother(store, id)) {  // finds: search-in-loop
            sum += item->weight;
        }
    }
    return sum;
}

double heavierThan(const Store& store, double weight) {
    double sum = 0;
    for (const Item& item : store.all()) {
        sum += item.weight > weight ? item.weight : 0;
    }
    return sum;
}

double walkedForEach(const Store& store, const std::vector<double>& weights) {
    double sum = 0;
    for (const double weight : weights) {
        sum += heavierThan(store, weight);  // finds: walk-in-loop
    }
    return sum;
}

int searchedInEachOwnList(const std::vector<std::vector<int>>& lists, int wanted) {
    int count = 0;
    for (const std::vector<int>& list : lists) {
        count += std::ranges::find(list, wanted) != list.end() ? 1 : 0;
    }
    return count;
}

int hashed(const std::unordered_set<int>& items, const std::vector<std::string>& wanted) {
    int count = 0;
    for (const std::string& name : wanted) {
        count += items.contains(static_cast<int>(name.size())) ? 1 : 0;  // finds: map-by-number
    }
    return count;
}

void emptied(std::vector<int>& queue) {
    while (!queue.empty()) {
        queue.erase(queue.begin());  // finds: shifting-in-loop
    }
}

void emptiedFromTheEnd(std::vector<int>& queue) {
    while (!queue.empty()) {
        queue.pop_back();
    }
}

double rowByRow(const std::vector<std::vector<double>>& rows, int times) {
    double sum = 0;
    for (int t = 0; t < times; ++t) {
        for (const auto& row : rows) {  // finds: list-of-lists
            for (const double v : row) {
                sum += v * t;
            }
        }
    }
    return sum;
}

double inAHotPlace(const std::list<double>& values, const std::map<int, double>& byId,
                   const std::vector<std::unique_ptr<Item>>& items, int times) {
    double sum = 0;
    for (int t = 0; t < times; ++t) {
        for (const double v : values) {  // finds: map-walked
            sum += v * t;
        }
        for (const auto& [id, v] : byId) {  // finds: map-walked
            sum += v * id;
        }
        for (const auto& item : items) {  // finds: list-of-pointers
            sum += item->weight * t;
        }
    }
    return sum;
}

std::size_t madeEachTime(const std::vector<Item>& items) {
    std::size_t most = 0;
    for (const Item& item : items) {
        std::vector<int> parts;  // finds: container-made-in-loop
        for (int i = 0; i < item.id; ++i) {
            parts.push_back(i);  // finds: clang-tidy:performance-inefficient-vector-operation
        }
        most = std::max(most, parts.size());
    }
    return most;
}

std::vector<std::vector<int>> madeToBeKept(const std::vector<Item>& items) {
    std::vector<std::vector<int>> all;
    all.reserve(items.size());
    for (const Item& item : items) {
        std::vector<int> parts;
        parts.reserve(static_cast<std::size_t>(item.id));
        for (int i = 0; i < item.id; ++i) {
            parts.push_back(i);
        }
        all.push_back(std::move(parts));
    }
    return all;
}

std::size_t madeOnce(const std::vector<Item>& items) {
    std::size_t most = 0;
    std::vector<int> parts;
    for (const Item& item : items) {
        parts.clear();
        for (int i = 0; i < item.id; ++i) {
            parts.push_back(i);
        }
        most = std::max(most, parts.size());
    }
    return most;
}

void oneTakenOut(std::vector<int>& items, int gone) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i] == gone) {
            items.erase(items.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }
}

int clearOfAll(const std::vector<double>& walls, int most) {
    const auto inside = [&](double at) {
        bool in = false;
        for (const double wall : walls) {
            in = wall > at ? !in : in;
        }
        return in;
    };
    int count = 0;
    for (int i = 0; i < most; ++i) {
        count += inside(i) ? 1 : 0;  // finds: walk-in-loop
    }
    return count + (inside(0.5) ? 1 : 0);
}

int ofWhatItIsGiven(const std::vector<std::vector<int>>& lists) {
    const auto sumOf = [](const std::vector<int>& list) {
        int sum = 0;
        for (const int i : list) {
            sum += i;
        }
        return sum;
    };
    int most = 0;
    for (const std::vector<int>& list : lists) {
        most = std::max(most, sumOf(list));
    }
    return most;
}

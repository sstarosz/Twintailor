## how-to-work
A finding is a lead, not a verdict. The tool reads code: it does not know how many items there are or how often the code runs.
Take the findings from the top, one at a time:

1. **Read the code and its callers.** How many items are there in real use, and how often does it run? A handful of items, or
   once at start-up: leave it.
2. **Measure first** with the project's benchmark, a profiler, or a timer around the function, in an optimised build on real
   data. If the function is not seen in the time, leave it.
3. **Change one thing**, the smallest change that removes the work. Removing work beats doing it faster, and a better data
   structure beats a cleverer loop. Nothing here needs intrinsics, compiler flags or a certain processor.
4. **Test and measure again.** The results must be the same. If it is not clearly faster, take the change back: simpler code
   is worth more than a gain nobody can measure.
5. **When a finding is wrong or not worth it**, say why in the code, and it is not reported again:
   `// perfaudit: allow(rule-name) the reason`, on the line or right above it.

Report what was measured before and after, and which findings were left and why.

## unchanging-call-in-loop
**Why it is slow.** The same answer is worked out again in every turn. If the call itself loops, n items become n × m steps.

**Do.** Call it once before the loop and keep the result in a `const` variable. If the loop is often empty or seldom gets to the
call, work it out on first use instead.

**Leave it when** the call has an effect that is wanted each time, or reads something the loop changes in a way that the tool
cannot see: a global, or the same object through another pointer. Check what the called function reads.

## repeated-call
**Why it is slow.** The second call does all the work again to get the answer that is already there.

**Do.** Keep the first result in a `const` variable. If the calls are in different functions, work it out in their caller and
hand it down. Do not add a cache: a cache has to be kept right, a variable does not.

**Leave it when** something between the calls changes what the function reads (look for what the tool cannot see: globals,
other pointers to the same object), or the calls are on paths where usually only one runs.

## repeated-lookup
**Why it is slow.** Each `contains`, `find`, `at` or `[]` finds the same key from the start again.

**Do.** Keep what the first lookup found: `if (const auto it = map.find(key); it != map.end()) use(it->second);`. To insert what
is missing, use `try_emplace`, which finds and inserts at once and says which it did.

**Leave it when** the map is changed in between, so that the iterator would no longer hold.

## repeated-pass
**Why it is slow.** Each pass brings all items from memory again. Once they no longer fit in the cache, going through them is
most of the cost, and two passes cost about twice as much as one that does both.

**Do.** Do both in one loop if each item's work needs only that item. For several results, one loop that fills a small struct
reads better than several calls of algorithms. Also look at whether one of the passes is needed at all.

**Leave it when** the second pass needs the whole result of the first (a sum, a sorted order, a neighbour's new value), when an
early `return` in the first usually saves the second, or when the list is short. Two passes that each do one simple thing can be
faster than one that the compiler can no longer vectorise: measure.

## all-pairs
**Why it is slow.** n items give n² steps. It is unseen with 20 items and stands still with 20 000.

**Do.** Ask what the inner loop is looking for.
- The same value: put the items in a hash map by it, or sort and compare neighbours.
- What is near: a grid or a tree, or sort along one axis and stop when the distance is too large.
- The largest, smallest or sum: work it out once before.

**Leave it when** n is small and stays small, or every pair really has to be handled. Then say so with `allow`.

## search-in-loop
**Why it is slow.** n searches through m items are n × m steps. It is the most common way in which code that was fast in a test is
slow with real data.

**Do.** One of, the simplest first:
- If the caller already knows the index or has the item, hand it over and do not search.
- Build a lookup once before the loop: `std::unordered_map<Key, Index>`, or a `std::vector<Index>` by id when ids are small
  whole numbers.
- Sort once, then `std::ranges::lower_bound`, when the list is read much more often than changed.
- If many places search the same list, its owner should keep the lookup.

**Leave it when** the list is short (below a few dozen small items a search is as fast as a hash), or when building the lookup
costs more than the searches it saves.

## walk-in-loop
**Why it is slow.** For each of n items all m of something else are gone through, each time from the start: n × m steps, hidden
behind a function call that looks cheap.

**Do.** Turn it round: one walk that works out the answers for all n items at once, such as one that counts the uses of every
parameter instead of one call for each. Or work out once before the loop what the function needs each time.

**Leave it when** each turn really needs all of the data in another way, n or m is small, or the function stops early in nearly
every call.

## shifting-in-loop
**Why it is slow.** `erase` or `insert` in a vector moves everything behind it. In a loop that is n² moves.

**Do.**
- To remove some: `std::erase_if`, which moves each item once.
- To take from the front: an index that moves on, or `std::deque`.
- When order does not matter: swap with the last item and `pop_back`.
- To insert many: append them, then sort or merge once.

**Leave it when** the loop ends after the first removal, or the vector is short.

## container-made-in-loop
**Why it is slow.** Each turn asks the system for memory, lets it grow in steps, and gives it back. That often costs more than the
work done with it.

**Do.** Declare it before the loop and `clear()` it at the start of each turn: it keeps its memory. In a function that is itself
called in a loop, take the buffer from the caller or keep it as a member. Use `std::array` when the largest size is small and
known. `reserve` helps less: it still allocates once a turn.

**Leave it when** each one is kept afterwards, or turns run on several threads at once (then one buffer for each thread). A
shared buffer makes the code harder to follow: do it only where it is hot.

## list-read-once
**Why it is slow.** The list is written to memory and read back only once, so the time and the allocation buy nothing.

**Do.** Use each item where it is found, in the first loop. To split the steps for readability, use a lambda or a
`std::views::filter`, neither of which stores anything.

**Leave it when** the first loop must be finished before the second begins (it may refuse, or the second changes what the first
reads).

## map-by-number
**Why it is slow.** A map or a hash follows pointers for each lookup. A whole number can be the index itself.

**Do.** If the numbers are dense (most of 0 … n are used), use a `std::vector` with the number as index, and an empty value or
`std::optional` for what is missing. If they are sparse but seldom change, a sorted vector of pairs.

**Leave it when** the numbers are large and sparse, such as ids from outside or hashes.

## map-walked
**Why it is slow.** The items of `std::map`, `std::set`, `std::list` and `std::unordered_map` are memory blocks of their own.
Going to the next one is a jump to somewhere else, and the processor has to wait for it.

**Do.** If it is mostly gone through and seldom looked up, a `std::vector`, sorted if the order matters. If it is both, keep the
items in a vector and only the key and index in the map.

**Leave it when** it is small, or changes in the middle all the time while others hold references to its items.

## list-of-lists
**Why it is slow.** Every inner list has its own allocation and lies somewhere else. Short ones are the worst: three pointers and
a jump for a few items.

**Do.** One flat `std::vector` of all items and one of where each part begins (`begins[i]` to `begins[i + 1]`), given out as a
`std::span`. For a table with equal rows, one vector and `row * width + column`.

**Leave it when** the inner lists grow and shrink by themselves, are few and long, or each is filled by another thread.

## list-of-pointers
**Why it is slow.** Each item is a jump to somewhere else in memory, and an allocation when it is made.

**Do.** Keep the items themselves in the vector. If others point at them, give them an index or a handle instead of a pointer.

**Leave it when** the items are of different derived classes, are very large and often reordered, or their address must not
change. For derived classes, a `std::variant` or one vector for each kind is an option.

## hot-and-cold-together
**Why it is slow.** Memory comes in blocks of about 64 bytes. When a loop needs 16 bytes of a struct of 200, most of what is
fetched is not used, and fewer items fit in the cache.

**Do.** Split the struct by who uses it: what the hot loop reads in one array, the rest in a second array with the same index. If
only one or two fields are hot, each can be an array of its own. What is used together stays together.

**Leave it when** there are few items, or most of the time goes elsewhere in the loop. It changes every place that uses the
struct, so measure first: copy the hot fields into an array of their own before the loop and see what that wins.

## apart-but-used-together
**Why it is slow.** Arrays side by side are good when they are read in order. When the index jumps about, each array is another
place that has to be fetched: x, y and z apart cost three waits, together one.

**Do.** Put what is read at the same jumping index into one struct and keep an array of that. If one loop jumps and others go in
order, decide for the one that takes the most time. Also consider sorting the items so that neighbours in the work are neighbours
in memory: it helps every loop and changes no code in them.

**Leave it when** the arrays are small enough to stay in the cache, or the loops that go in order are the ones that count.

## padding
**Why it is slow.** The compiler leaves gaps so that each field starts where its type needs it. A smaller struct means more items
in each block of memory that is fetched.

**Do.** Order the fields from the largest alignment to the smallest. Keep a comment or a group that helps the reader if the gain
is small.

**Leave it when** the order is fixed by a file format, a graphics card or another language, or aggregate initialisers without
names depend on it. Look for those first: they compile and go wrong.

## copy-returned
**Why it is slow.** Each call allocates and copies the whole container, also when the caller only reads one item.

**Do.** Return `const T&` or a `std::span`. In a hot place also check that the caller does not copy it again
(`const auto& x = …`, not `auto x = …`).

**Leave it when** the caller needs its own copy, the member may change while the result is in use, or another thread may change
it.

## clang-tidy
These come from clang-tidy, and each check has a page:
`https://clang.llvm.org/extra/clang-tidy/checks/performance/<name>.html`. Most are needless copies with a safe, small fix, such as
`const auto&` in a loop or a `const&` parameter. They seldom make a program much faster alone, so take those in hot loops first
and do the rest while you are in the file anyway.

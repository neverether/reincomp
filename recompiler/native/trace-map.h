#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

// The lifter moves its traces into the output module in the iteration order
// of a std::unordered_map<uint64_t, Function *>. That order is the standard
// library's: the browser tools use libc++ with a 32-bit size_t, where
// std::hash<uint64_t> is MurmurHash2 over the key's two words. A native lifter
// built with another library, or with a 64-bit size_t, lists the same traces
// in another order and emits a different object. This map keeps the browser
// order on every host: libc++'s hash table, bucket growth and node links,
// with the hash and the size type as parameters so a test can check the table
// against the host's own libc++.
namespace reincomp {

inline uint32_t Libcxx32Hash(uint64_t key) {
  const uint32_t m = 0x5bd1e995;
  uint32_t h = 8;
  for (uint32_t k : {static_cast<uint32_t>(key), static_cast<uint32_t>(key >> 32)}) {
    k *= m;
    k ^= k >> 24;
    k *= m;
    h *= m;
    h ^= k;
  }
  h ^= h >> 13;
  h *= m;
  h ^= h >> 15;
  return h;
}

struct Libcxx32TraceHash {
  uint32_t operator()(uint64_t key) const { return Libcxx32Hash(key); }
};

template <class Size>
Size LibcxxNextPrime(Size n) {
  auto prime = [](Size v) {
    if (v < 2) return false;
    for (Size d = 2; d <= v / d; ++d)
      if (v % d == 0) return false;
    return true;
  };
  while (!prime(n)) ++n;
  return n;
}

template <class Value, class Hash = Libcxx32TraceHash, class Size = uint32_t>
class LibcxxHashMap {
  struct Link {
    Link *next = nullptr;
  };
  struct Node : Link {
    Size hash;
    std::pair<const uint64_t, Value> value;
    Node(Size h, uint64_t key) : hash(h), value(key, Value{}) {}
  };

  Link anchor;
  std::vector<Link *> buckets;
  std::vector<std::unique_ptr<Node>> storage;
  Size count = 0;

  static bool HashPower2(Size bc) { return bc > 2 && !(bc & (bc - 1)); }
  static Size Constrain(Size h, Size bc) {
    return !(bc & (bc - 1)) ? h & (bc - 1) : (h < bc ? h : h % bc);
  }
  static Node *AsNode(Link *link) { return static_cast<Node *>(link); }

  void DoRehash(Size nbc) {
    buckets.assign(nbc, nullptr);
    Link *pp = &anchor;
    Link *cp = pp->next;
    if (!cp) return;
    Size chash = Constrain(AsNode(cp)->hash, nbc);
    buckets[chash] = pp;
    Size phash = chash;
    for (pp = cp, cp = cp->next; cp != nullptr; cp = pp->next) {
      chash = Constrain(AsNode(cp)->hash, nbc);
      if (chash == phash) {
        pp = cp;
      } else if (buckets[chash] == nullptr) {
        buckets[chash] = pp;
        pp = cp;
        phash = chash;
      } else {
        pp->next = cp->next;
        cp->next = buckets[chash]->next;
        buckets[chash]->next = cp;
      }
    }
  }

  void Rehash(Size n) {
    if (n == 1) n = 2;
    else if (n & (n - 1)) n = LibcxxNextPrime<Size>(n);
    if (n > static_cast<Size>(buckets.size())) DoRehash(n);
  }

  Node *Lookup(uint64_t key, Size hash) const {
    const Size bc = static_cast<Size>(buckets.size());
    if (!bc) return nullptr;
    const Size chash = Constrain(hash, bc);
    Link *nd = buckets[chash];
    if (!nd) return nullptr;
    for (nd = nd->next; nd && (AsNode(nd)->hash == hash || Constrain(AsNode(nd)->hash, bc) == chash); nd = nd->next)
      if (AsNode(nd)->value.first == key) return AsNode(nd);
    return nullptr;
  }

 public:
  class iterator {
    Link *link;
   public:
    explicit iterator(Link *l) : link(l) {}
    std::pair<const uint64_t, Value> &operator*() const { return AsNode(link)->value; }
    std::pair<const uint64_t, Value> *operator->() const { return &AsNode(link)->value; }
    iterator &operator++() { link = link->next; return *this; }
    iterator operator++(int) { iterator old = *this; link = link->next; return old; }
    bool operator==(const iterator &o) const { return link == o.link; }
    bool operator!=(const iterator &o) const { return link != o.link; }
  };

  LibcxxHashMap() = default;
  LibcxxHashMap(const LibcxxHashMap &) = delete;
  LibcxxHashMap &operator=(const LibcxxHashMap &) = delete;

  iterator begin() const { return iterator(anchor.next); }
  iterator end() const { return iterator(nullptr); }
  size_t size() const { return count; }
  size_t bucket_count() const { return buckets.size(); }

  iterator find(uint64_t key) const {
    Node *node = Lookup(key, static_cast<Size>(Hash()(key)));
    return iterator(node);
  }

  Value &operator[](uint64_t key) {
    const Size hash = static_cast<Size>(Hash()(key));
    if (Node *found = Lookup(key, hash)) return found->value.second;
    storage.push_back(std::make_unique<Node>(hash, key));
    Node *node = storage.back().get();
    Size bc = static_cast<Size>(buckets.size());
    if (static_cast<float>(count + 1) > static_cast<float>(bc) * 1.0f || bc == 0) {
      Rehash(std::max<Size>(2 * bc + !HashPower2(bc), static_cast<Size>(std::ceil(static_cast<float>(count + 1)))));
      bc = static_cast<Size>(buckets.size());
    }
    const Size chash = Constrain(hash, bc);
    Link *pn = buckets[chash];
    if (pn == nullptr) {
      pn = &anchor;
      node->next = pn->next;
      pn->next = node;
      buckets[chash] = pn;
      if (node->next) buckets[Constrain(AsNode(node->next)->hash, bc)] = node;
    } else {
      node->next = pn->next;
      pn->next = node;
    }
    ++count;
    return node->value.second;
  }
};

}  // namespace reincomp

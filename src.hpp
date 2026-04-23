#ifndef SRC_HPP
#define SRC_HPP
#include <cstddef>

/**
 * 枚举类，用于枚举可能的置换策略
 */
enum class ReplacementPolicy { kDEFAULT = 0, kFIFO, kLRU, kMRU, kLRU_K };

/**
 * @brief 该类用于维护每一个页对应的信息以及其访问历史，用于在尝试置换时查询需要的信息。
 */
class PageNode {
public:
  PageNode(std::size_t page_id, std::size_t max_history) 
    : page_id_(page_id), max_history_(max_history) {
    access_history_ = new std::size_t[max_history];
    access_count_ = 0;
    first_access_time_ = 0;
    for (std::size_t i = 0; i < max_history; ++i) {
      access_history_[i] = 0;  // 0 means no access
    }
  }
  
  ~PageNode() {
    delete[] access_history_;
  }
  
  std::size_t GetPageId() const { return page_id_; }
  
  void RecordAccess(std::size_t timestamp) {
    if (access_count_ == 0) {
      first_access_time_ = timestamp;
    }
    
    // Shift existing accesses to make room for new one
    for (std::size_t i = max_history_ - 1; i > 0; --i) {
      access_history_[i] = access_history_[i - 1];
    }
    access_history_[0] = timestamp;
    
    if (access_count_ < max_history_) {
      access_count_++;
    }
  }
  
  std::size_t GetLastAccessTime() const {
    return (access_count_ > 0) ? access_history_[0] : 0;
  }
  
  std::size_t GetKthLastAccessTime(std::size_t k) const {
    if (k <= access_count_) {
      return access_history_[k - 1];
    }
    return 0;  // Return 0 for -∞ (no access)
  }
  
  std::size_t GetFirstAccessTime() const {
    return first_access_time_;
  }
  
  std::size_t GetAccessCount() const {
    return access_count_;
  }

private:
  std::size_t page_id_;
  std::size_t max_history_;
  std::size_t* access_history_;
  std::size_t access_count_;
  std::size_t first_access_time_;
};

class ReplacementManager {
public:
  constexpr static std::size_t npos = -1;

  ReplacementManager() = delete;

  /**
   * @brief 初始化整个类
   * @param max_size 缓存池可以容纳的页数量的上限
   * @param k LRU-K所基于的常数k，在类销毁前不会变更
   * @param default_policy 在置换时，如果没有显式指示，则默认使用default_policy作为策略
   * @note 我们将保证default_policy的值不是ReplacementPolicy::kDEFAULT。
   */
  ReplacementManager(std::size_t max_size, std::size_t k, ReplacementPolicy default_policy) {
    max_size_ = max_size;
    k_ = k;
    default_policy_ = default_policy;
    current_size_ = 0;
    timestamp_ = 1;  // Start from 1, 0 means no access
    
    pages_ = new PageNode*[max_size];
    for (std::size_t i = 0; i < max_size; ++i) {
      pages_[i] = nullptr;
    }
  }

  /**
   * @brief 析构函数
   * @note 我们将对代码进行Valgrind Memcheck，请保证你的代码不发生内存泄漏
   */
  ~ReplacementManager() {
    for (std::size_t i = 0; i < max_size_; ++i) {
      if (pages_[i] != nullptr) {
        delete pages_[i];
      }
    }
    delete[] pages_;
  }

  /**
   * @brief 重设当前默认的缓存置换政策
   * @param default_policy 新的默认政策，保证default_policy不是ReplacementPolicy::kDEFAULT
   */
  void SwitchDefaultPolicy(ReplacementPolicy default_policy) {
    default_policy_ = default_policy;
  }

  /**
   * @brief 访问某个页面。
   * @param page_id 访问页的编号
   * @param evict_id 需要被置换的页编号，如果不需要置换请将其设置为npos
   * @param policy 如果需要置换，那么置换所基于的策略
   * (a) 若访问的页已经在缓存池中，那么直接记录其访问信息。
   * (b) 若访问的页不在缓存池中，那么：
   *    1. 若缓存池已满，就从中依照policy置换一个页（彻底删除其对应节点），并将新访问的页加入缓存池，记录其访问
   *    2. 若缓存池未满，则直接将其加入缓存池并记录其访问
   * @note 我们不保证page_id在调用间连续，也不保证page_id的范围，只保证page_id在std::size_t内
   */
  void Visit(std::size_t page_id, std::size_t &evict_id, ReplacementPolicy policy = ReplacementPolicy::kDEFAULT) {
    evict_id = npos;
    
    // Use default policy if kDEFAULT is specified
    if (policy == ReplacementPolicy::kDEFAULT) {
      policy = default_policy_;
    }
    
    // Check if page already exists in cache
    std::size_t page_index = FindPageIndex(page_id);
    
    if (page_index != npos) {
      // Page exists, just record the access
      pages_[page_index]->RecordAccess(timestamp_++);
      return;
    }
    
    // Page doesn't exist, need to add it
    if (Full()) {
      // Cache is full, need to evict a page
      std::size_t evict_index = FindEvictIndex(policy);
      if (evict_index != npos) {
        evict_id = pages_[evict_index]->GetPageId();
        delete pages_[evict_index];
        
        // Move all pages after evict_index one position to the left
        for (std::size_t i = evict_index; i < current_size_ - 1; ++i) {
          pages_[i] = pages_[i + 1];
        }
        
        current_size_--;
      }
    }
    
    // Add the new page
    if (!Full()) {
      PageNode* new_page = new PageNode(page_id, k_);
      new_page->RecordAccess(timestamp_++);
      pages_[current_size_] = new_page;
      current_size_++;
    }
  }

  /**
   * @brief 强制地删除特定的页（无论缓存池是否已满）
   * @param page_id 被删除页的编号
   * @return 如果成功删除，则返回true; 如果该页不存在于缓存池中，则返回false
   * 如果page_id存在于缓存池中，则删除它；否则，直接返回false
   */
  bool RemovePage(std::size_t page_id) {
    std::size_t page_index = FindPageIndex(page_id);
    
    if (page_index == npos) {
      return false;  // Page not found
    }
    
    // Delete the page
    delete pages_[page_index];
    
    // Move all pages after page_index one position to the left
    for (std::size_t i = page_index; i < current_size_ - 1; ++i) {
      pages_[i] = pages_[i + 1];
    }
    
    current_size_--;
    pages_[current_size_] = nullptr;  // Set the last position to nullptr
    
    return true;
  }

  /**
   * @brief 查询特定策略下首先被置换的页
   * @param policy 置换策略
   * @return 当前策略下会被置换的页的编号。若缓存池没满，则返回npos
   * 不对缓存池做任何修改，只查询在需要置换的情况下，基于给定的政策，应该置换哪个页。
   * @note 如果缓存池没有满，请直接返回npos
   */
  [[nodiscard]] std::size_t TryEvict(ReplacementPolicy policy = ReplacementPolicy::kDEFAULT) const {
    if (!Full()) {
      return npos;
    }
    
    // Use default policy if kDEFAULT is specified
    if (policy == ReplacementPolicy::kDEFAULT) {
      policy = default_policy_;
    }
    
    std::size_t evict_index = FindEvictIndex(policy);
    if (evict_index != npos) {
      return pages_[evict_index]->GetPageId();
    }
    
    return npos;
  }

  /**
   * @brief 返回当前缓存管理器是否为空。
   */
  [[nodiscard]] bool Empty() const {
    return current_size_ == 0;
  }

  /**
   * @brief 返回当前缓存管理器是否已满（即是否页数量已经达到上限）
   */
  [[nodiscard]] bool Full() const {
    return current_size_ >= max_size_;
  }

  /**
   * @brief 返回当前缓存管理器中页的数量
   */
  [[nodiscard]] std::size_t Size() const {
    return current_size_;
  }

private:
  std::size_t max_size_;
  std::size_t k_;
  ReplacementPolicy default_policy_;
  std::size_t current_size_;
  std::size_t timestamp_;
  PageNode** pages_;
  
  // Helper methods
  std::size_t FindPageIndex(std::size_t page_id) const {
    for (std::size_t i = 0; i < current_size_; ++i) {
      if (pages_[i] != nullptr && pages_[i]->GetPageId() == page_id) {
        return i;
      }
    }
    return npos;
  }
  
  std::size_t FindEvictIndex(ReplacementPolicy policy) const {
    if (current_size_ == 0) return npos;
    
    std::size_t evict_index = 0;
    
    switch (policy) {
      case ReplacementPolicy::kFIFO: {
        std::size_t earliest_time = pages_[0]->GetFirstAccessTime();
        for (std::size_t i = 1; i < current_size_; ++i) {
          if (pages_[i]->GetFirstAccessTime() < earliest_time) {
            earliest_time = pages_[i]->GetFirstAccessTime();
            evict_index = i;
          }
        }
        break;
      }
      case ReplacementPolicy::kLRU: {
        std::size_t earliest_last_access = pages_[0]->GetLastAccessTime();
        for (std::size_t i = 1; i < current_size_; ++i) {
          if (pages_[i]->GetLastAccessTime() < earliest_last_access) {
            earliest_last_access = pages_[i]->GetLastAccessTime();
            evict_index = i;
          }
        }
        break;
      }
      case ReplacementPolicy::kMRU: {
        std::size_t latest_last_access = pages_[0]->GetLastAccessTime();
        for (std::size_t i = 1; i < current_size_; ++i) {
          if (pages_[i]->GetLastAccessTime() > latest_last_access) {
            latest_last_access = pages_[i]->GetLastAccessTime();
            evict_index = i;
          }
        }
        break;
      }
      case ReplacementPolicy::kLRU_K: {
        std::size_t earliest_kth_access = pages_[0]->GetKthLastAccessTime(k_);
        std::size_t earliest_first_access = pages_[0]->GetFirstAccessTime();
        
        for (std::size_t i = 1; i < current_size_; ++i) {
          std::size_t current_kth_access = pages_[i]->GetKthLastAccessTime(k_);
          std::size_t current_first_access = pages_[i]->GetFirstAccessTime();
          
          if (current_kth_access < earliest_kth_access) {
            earliest_kth_access = current_kth_access;
            earliest_first_access = current_first_access;
            evict_index = i;
          } else if (current_kth_access == earliest_kth_access && current_first_access < earliest_first_access) {
            earliest_first_access = current_first_access;
            evict_index = i;
          }
        }
        break;
      }
      default:
        return npos;
    }
    
    return evict_index;
  }
};
#endif
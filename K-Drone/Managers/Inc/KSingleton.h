#pragma once

#include "esp_err.h"

namespace KDrone
{
template <typename T> 
class KSingleton
{
  public:
    static T &GetInstance() noexcept
    {
        static T instance;
        return instance;
    }

    KSingleton(const KSingleton &) = delete;
    KSingleton &operator=(const KSingleton &) = delete;
    KSingleton(KSingleton &&) = delete;
    KSingleton &operator=(KSingleton &&) = delete;

    virtual esp_err_t Init() = 0;
    virtual esp_err_t Deinit() = 0;

  protected:
    KSingleton() = default;
    virtual ~KSingleton() = default;
};
} // namespace KDrone

// KSingleton<ClassName>을 public 상속한 클래스의 private 영역에 선언합니다.
#define K_DECLARE_SINGLETON(ClassName)                                                                                 \
    friend class KSingleton<ClassName>;                                                                                \
    ClassName() = default;                                                                                             \
    ~ClassName() noexcept

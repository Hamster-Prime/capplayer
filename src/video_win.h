#pragma once
// Minimal COM owner usable on both MinGW-w64 and MSVC.
#include <unknwn.h>
#include <utility>
namespace cap::detail {
template<class T> class Ptr {
    T* v=nullptr;
public:
    Ptr()=default;
    explicit Ptr(T* adopt):v(adopt){}
    ~Ptr(){ reset(); }
    Ptr(const Ptr& x):v(x.v){if(v)v->AddRef();}
    Ptr(Ptr&& x) noexcept:v(std::exchange(x.v,nullptr)){}
    Ptr& operator=(Ptr x){ std::swap(x.v,v);return *this; }
    void reset(){if(v)v->Release();v=nullptr;}
    T* get() const {return v;}
    T* operator->() const {return v;}
    explicit operator bool() const {return v!=nullptr;}
    T** put(){reset();return &v;}
    void** ppv(){return reinterpret_cast<void**>(put());}
};
}

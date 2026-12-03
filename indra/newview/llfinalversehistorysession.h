// Copyright 2026 Finalverse contributors. SPDX-License-Identifier: LGPL-2.1-only
#pragma once
#include <filesystem>
#include <string>
#include <stdexcept>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <cerrno>
namespace finalverse::history {
struct Fd { int n=-1; ~Fd(){if(n>=0)::close(n);} };
inline int parent(const std::filesystem::path& path) {
    if (!path.is_absolute() || path.filename().empty()) throw std::runtime_error("Absolute history session path required");
    Fd fd{::open("/", O_RDONLY|O_DIRECTORY|O_CLOEXEC)};
    for (const auto& part : path.parent_path().relative_path()) {
        const auto name=part.string();
        if(name=="."||name==".."||name.empty()) throw std::runtime_error("Unsafe history session path");
        const int next=::openat(fd.n,name.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if(next<0) throw std::runtime_error("History session parent unavailable or symbolic link");
        ::close(fd.n);fd.n=next;
    }
    struct stat st{};
    if(::fstat(fd.n,&st) || st.st_uid!=::getuid() || (st.st_mode&0022))
        throw std::runtime_error("History session parent must be owned and not writable by others");
    const int result=fd.n;fd.n=-1;return result;
}
inline std::string read(const std::filesystem::path& path) {
    Fd dir{parent(path)};
    Fd fd{::openat(dir.n,path.filename().c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK)};
    if(fd.n<0 && errno==ENOENT)return {};
    struct stat st{};
    if(fd.n<0 || ::fstat(fd.n,&st) || !S_ISREG(st.st_mode) || st.st_uid!=::getuid() ||
       (st.st_mode&0077) || st.st_size<=0 || st.st_size>8192)
        throw std::runtime_error("Invalid private history session file");
    std::string bytes(size_t(st.st_size),'\0');size_t off=0;
    while(off<bytes.size()) {const auto n=::read(fd.n,bytes.data()+off,bytes.size()-off);if(n<=0)throw std::runtime_error("History session read failed");off+=size_t(n);}
    char extra;if(::read(fd.n,&extra,1)!=0)throw std::runtime_error("History session changed during read");
    return bytes;
}
inline bool write(const std::filesystem::path& path,const std::string& bytes) {
    try {
        if(bytes.empty()||bytes.size()>8192)return false;
        Fd dir{parent(path)};
        struct stat st{};
        if(::fstatat(dir.n,path.filename().c_str(),&st,AT_SYMLINK_NOFOLLOW)==0 &&
           (!S_ISREG(st.st_mode)||st.st_uid!=::getuid()||(st.st_mode&0077)))return false;
        const std::string name=path.filename().string()+".part-"+std::to_string(::getpid());
        Fd fd{::openat(dir.n,name.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600)};
        if(fd.n<0)return false;
        size_t off=0;bool ok=true;
        while(off<bytes.size()) {const auto n=::write(fd.n,bytes.data()+off,bytes.size()-off);if(n<=0){ok=false;break;}off+=size_t(n);}
        ok=ok&&::fsync(fd.n)==0;
        if(ok)ok=::renameat(dir.n,name.c_str(),dir.n,path.filename().c_str())==0;
        if(!ok)::unlinkat(dir.n,name.c_str(),0);
        return ok;
    } catch(...) {return false;}
}
}

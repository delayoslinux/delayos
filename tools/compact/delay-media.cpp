// Read-only media adapter for the initramfs. A bounded cache serves only requested XZ blocks.
#define FUSE_USE_VERSION 31
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fuse3/fuse.h>
#include <lzma.h>
#include <malloc.h>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <thread>
#include <time.h>
#include <unistd.h>
#include <vector>
#include <zstd.h>
using std::string;
using bytes = std::vector<unsigned char>;
using u32 = uint32_t;
using u64 = uint64_t;
static constexpr u64 MiB = 1048576;
static constexpr u32 Kernel = 0xffffffff, Init = 0xfffffffe;
static void require(bool valid, const char *msg) {
    if (!valid)
        throw std::runtime_error(msg);
}
struct Input {
    int fd = -1;
    u64 len = 0;
    void openpath(const char *path) {
        fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        struct stat st{};
        require(fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0, path);
        len = st.st_size;
    }
    void get(u64 off, void *dst, size_t n) const {
        require(off <= len && len - off >= n, "range beyond end of input");
        for (auto p = (unsigned char *)dst; n;) {
            ssize_t got = pread(fd, p, n, off);
            if (got < 0 && errno == EINTR)
                continue;
            require(got > 0, "short read");
            p += got;
            n -= got;
            off += got;
        }
    }
    bytes unpack(u64 off, u32 n, u32 length) const {
        require(n && length && n <= 70 * MiB && length <= 64 * MiB, "bad compressed lengths");
        bytes buf(n), out(length);
        get(off, buf.data(), n);
        size_t from = 0, to = 0;
        uint64_t limit = 96 * MiB;
        auto ret =
            lzma_stream_buffer_decode(&limit, 0, nullptr, buf.data(), &from, n, out.data(), &to, length);
        require(ret == LZMA_OK && to == length && from == n, "damaged XZ block");
        return out;
    }
};
struct Reader {
    bytes b;
    size_t pos = 0;
    u32 get() {
        require(pos + 4 <= b.size(), "truncated index");
        u32 v = 0;
        memcpy(&v, b.data() + pos, 4);
        pos += 4;
        return v;
    }
    string path() {
        u32 n = get();
        require(n && n <= 1024 && pos + n <= b.size(), "bad path length");
        string s((char *)b.data() + pos, n);
        pos += n;
        require(
            s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+_.:/@-") ==
                    string::npos &&
                (s.starts_with("delayos/") || s.starts_with("arch/x86_64/")) &&
                s.find("//") == string::npos && s.find("/.") == string::npos && s.back() != '/',
            "invalid path");
        return "/" + s;
    }
};
struct Chunk {
    u64 offset;
    u32 stored, plain;
};
struct Object {
    u32 start, offset, raw, len, zlevel;
};
struct Span {
    u64 begin;
    u32 id;
};
struct File {
    u64 size = 0;
    bool dir = false;
    std::vector<Span> parts;
};
struct CacheSlot {
    bytes data;
    u64 stamp = 0;
};
class Media {
    Input media, kernel, init;
    std::vector<Chunk> blocks;
    std::vector<Object> objs;
    std::map<string, File> files;
    std::map<u64, CacheSlot> cache;
    u64 capacity = 64 * MiB, used = 0, clock = 0;
    u64 misses = 0, reads = 0;
    void reserve(u64 n) {
        while (used + n > capacity && !cache.empty()) {
            auto it = std::min_element(cache.begin(), cache.end(),
                                       [](auto &a, auto &b) { return a.second.stamp < b.second.stamp; });
            used -= it->second.data.size();
            cache.erase(it);
        }
    }
    const bytes &block(u32 i) {
        auto &entry = blocks.at(i);
        auto it = cache.find(i);
        if (it == cache.end()) {
            reserve(entry.plain);
            ++misses;
            auto b = media.unpack(entry.offset, entry.stored, entry.plain);
            used += b.size();
            it = cache.emplace(i, CacheSlot{std::move(b), 0}).first;
        }
        it->second.stamp = ++clock;
        return it->second.data;
    }
    void plain(const Object &o, u32 pos, unsigned char *dst, u32 n) {
        u64 in = (u64)o.offset + pos;
        if (o.start == Kernel || o.start == Init) {
            (o.start == Kernel ? kernel : init).get(in, dst, n);
            return;
        }
        u32 i = o.start;
        while (in >= blocks.at(i).plain)
            in -= blocks.at(i++).plain;
        while (n) {
            auto &buf = block(i++);
            size_t part = std::min<size_t>(n, buf.size() - in);
            memcpy(dst, buf.data() + in, part);
            n -= part;
            dst += part;
            in = 0;
        }
    }
    void readpart(u32 id, u32 pos, unsigned char *dst, u32 n) {
        auto &o = objs.at(id);
        if (!o.zlevel) {
            plain(o, pos, dst, n);
            return;
        }
        u64 key = (1ULL << 32) + id;
        auto it = cache.find(key);
        if (it == cache.end()) {
            bytes un(o.raw), result(ZSTD_compressBound(o.raw));
            plain(o, 0, un.data(), o.raw);
            std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> ctx(ZSTD_createCCtx(), ZSTD_freeCCtx);
            require(ctx != nullptr, "zstd allocation failed");
            auto opt = [&](ZSTD_cParameter k, int v) {
                require(!ZSTD_isError(ZSTD_CCtx_setParameter(ctx.get(), k, v)), "zstd parameter mismatch");
            };
            opt(ZSTD_c_compressionLevel, o.zlevel % 100);
            opt(ZSTD_c_nbWorkers, o.zlevel / 100);
            opt(ZSTD_c_checksumFlag, 1);
            auto out = ZSTD_compress2(ctx.get(), result.data(), result.size(), un.data(), un.size());
            require(out == o.len, "zstd reconstruction mismatch");
            result.resize(o.len);
            result.shrink_to_fit();
            reserve(o.len);
            used += o.len;
            it = cache.emplace(key, CacheSlot{std::move(result), 0}).first;
        }
        it->second.stamp = ++clock;
        memcpy(dst, it->second.data.data() + pos, n);
    }

  public:
    void start(const char *packed, const char *kern, const char *rd) {
        media.openpath(packed);
        kernel.openpath(kern);
        init.openpath(rd);
        unsigned long long ram = (u64)sysconf(_SC_PHYS_PAGES) * sysconf(_SC_PAGE_SIZE);
        // 주의(메모리): 이 캐시는 커널 페이지 캐시와 겹쳐요 (keep_cache). 크게 잡으면 그만큼 RAM만 더 써요.
        // The kernel keeps what was read (keep_cache, and the SquashFS on top has its own page cache), so
        // this cache only serves reads that land in a block decoded a moment ago. Blocks are 4 or 16 MiB.
        // It was RAM/10 up to 640 MiB: 443 MiB resident on a 4 GiB PC, 1.2 GiB seen on a 32 GiB PC.
        // Measured (4 GiB VM; A = cold read of 4200 files of the live image, B = 50 packages, 2.5 GiB):
        //   640 MiB  A 12.1 s  B 15.6 s      256 MiB  A 13.2 s  B 21.8 s      121 MiB  A 14.5 s  B 48.3 s
        // Packages share blocks with each other, so a small cache decodes the same block again and again:
        // below 256 MiB installing gets much slower. Up to 2.5 GiB of RAM the limit is what it was (RAM/10).
        capacity = std::clamp<u64>(ram / 10, 48 * MiB, 256 * MiB);
        if (const char *s = getenv("DELAY_MEDIA_CACHE_MIB"))
            capacity = std::clamp<u64>(strtoull(s, nullptr, 10), 32, 1024) * MiB;
        char magic[8];
        u32 h[2];
        media.get(0, magic, 8);
        media.get(8, h, 8);
        require(!memcmp(magic, "DLYPAK01", 8) && h[0] < 16 * MiB && h[1] < 32 * MiB, "bad media header");
        Reader r{media.unpack(16, h[0], h[1])};
        u64 off = 16 + h[0];
        u32 count = r.get();
        require(count && count <= 100000, "too many blocks");
        std::vector<u64> mediaSize(1, 0);
        for (u32 i = 0; i < count; ++i) {
            auto n = r.get(), raw = r.get();
            require(n && n <= 70 * MiB && raw && raw <= 64 * MiB, "unsupported block");
            mediaSize.push_back(mediaSize.back() + raw);
            blocks.push_back({off, n, raw});
            off += n;
        }
        require(off == media.len, "wrong media length");
        count = r.get();
        require(count && count < 1000000, "bad object count");
        for (u32 i = 0; i < count; ++i) {
            Object o{r.get(), r.get(), r.get(), r.get(), r.get()};
            require(o.raw && o.len && (o.start < blocks.size() || o.start == Init || o.start == Kernel),
                    "bad object range");
            require((o.raw == o.len && o.zlevel == 0) ||
                        ((o.zlevel == 19 || o.zlevel == 119 || o.zlevel == 3) && o.raw <= 128 * MiB &&
                         o.len <= 96 * MiB),
                    "unsupported transformation");
            if (o.start == Init || o.start == Kernel) {
                require(!o.zlevel && u64(o.offset) + o.raw <= (o.start == Init ? init.len : kernel.len),
                        "invalid boot reference");
            } else {
                require(o.offset < blocks[o.start].plain &&
                            u64(o.offset) + o.raw <= mediaSize.back() - mediaSize[o.start],
                        "invalid media reference");
            }
            objs.push_back(o);
        }
        count = r.get();
        require(count >= 2 && count < 4096, "wrong file count");
        files["/"].dir = true;
        for (u32 i = 0; i < count; ++i) {
            string p = r.path();
            for (auto j = p.find('/', 1); j != string::npos; j = p.find('/', j + 1)) {
                auto &d = files[p.substr(0, j)];
                require(!d.size, "bad directory");
                d.dir = true;
            }
            require(!files.contains(p), "duplicate path");
            auto &f = files[p];
            u32 n = r.get();
            require(n && n <= 2000000, "bad span count");
            for (u32 j = 0; j < n; ++j) {
                auto id = r.get();
                f.parts.push_back({f.size, id});
                f.size += objs.at(id).len;
            }
        }
        require(r.pos == r.b.size(), "bad index trailer");
        fprintf(stderr, "DelayOS media: %u files, %zu chunks, %llu MiB cache\n", count, blocks.size(),
                (unsigned long long)(capacity / MiB));
    }
    File *find(const char *p) {
        auto it = files.find(p);
        return it == files.end() ? nullptr : &it->second;
    }
    auto &listing() { return files; }
    // Gives the whole cache back to the system (nobody read for a while: the live desktop is idle).
    void drop() {
        if (cache.empty())
            return;
        cache.clear();
        used = 0;
        malloc_trim(0);
    }
    int readfile(File &f, void *to, size_t n, u64 off) {
        if (off >= f.size || !n)
            return 0;
        ++reads;
        n = std::min<u64>(n, f.size - off);
        size_t left = n;
        auto it = std::upper_bound(f.parts.begin(), f.parts.end(), off,
                                   [](u64 pos, auto &s) { return pos < s.begin; });
        --it;
        while (left) {
            auto &s = *it++;
            auto &o = objs[s.id];
            u32 pos = off - s.begin;
            u32 take = std::min<size_t>(left, o.len - pos);
            readpart(s.id, pos, (unsigned char *)to + n - left, take);
            off += take;
            left -= take;
        }
        return (int)n;
    }
    void printstats() {
        fprintf(stderr, "reads=%llu misses=%llu\n", (unsigned long long)reads, (unsigned long long)misses);
    }
};
static Media vol;
// One lock for the cache: the FUSE loop is single-threaded (-s), the only other thread is the idle timer.
static std::mutex vol_lock;
static time_t last_read = 0;
static int getattr_cb(const char *p, struct stat *st, fuse_file_info *) {
    auto f = vol.find(p);
    if (!f)
        return -ENOENT;
    memset(st, 0, sizeof(*st));
    st->st_mode = f->dir ? (S_IFDIR | 0555) : (S_IFREG | 0444);
    st->st_nlink = f->dir ? 2 : 1;
    st->st_size = f->size;
    st->st_blocks = (f->size + 511) / 512;
    st->st_blksize = 131072;
    return 0;
}
static int open_cb(const char *p, fuse_file_info *fi) {
    auto f = vol.find(p);
    if (!f)
        return -ENOENT;
    if (f->dir)
        return -EISDIR;
    if ((fi->flags & O_ACCMODE) != O_RDONLY)
        return -EACCES;
    fi->keep_cache = 1;
    fi->fh = (uintptr_t)f;
    return 0;
}
static int read_cb(const char *, char *p, size_t n, off_t off, fuse_file_info *fi) {
    if (off < 0)
        return -EINVAL;
    try {
        std::lock_guard<std::mutex> hold(vol_lock);
        last_read = time(nullptr);
        return vol.readfile(*(File *)fi->fh, p, n, off);
    } catch (const std::exception &e) {
        fprintf(stderr, "DelayOS read: %s\n", e.what());
        return -EIO;
    }
}
static int list_cb(const char *p, void *b, fuse_fill_dir_t fill, off_t, fuse_file_info *,
                   fuse_readdir_flags) {
    auto f = vol.find(p);
    if (!f)
        return -ENOENT;
    if (!f->dir)
        return -ENOTDIR;
    auto add = [&](const char *s) { return fill(b, s, nullptr, 0, (fuse_fill_dir_flags)0); };
    if (add(".") || add(".."))
        return 0;
    string base = p;
    if (base != "/")
        base += '/';
    for (auto &kv : vol.listing()) {
        auto &s = kv.first;
        if (s.size() > base.size() && s.starts_with(base) && s.find('/', base.size()) == string::npos)
            if (add(s.c_str() + base.size()))
                break;
    }
    return 0;
}
int main(int argc, char **argv) try {
    require(argc == 5 || argc == 6, "usage: delay-media PACK KERNEL INITRD MOUNTPOINT or --cat PATH");
    // 주의(메모리): 이걸 지우면 해제한 블록이 힙에 남아서 RSS가 캐시 한도보다 훨씬 커져요.
    // Every buffer of 1 MiB or more gets its own mapping and goes back to the system when freed. With
    // glibc's default (a threshold that grows to 32 MiB) the 4-16 MiB blocks and the scratch buffers of
    // the decoders stayed in the heap: the resident size was the high-water mark, not the cache.
    mallopt(M_MMAP_THRESHOLD, 1 << 20);
    mallopt(M_TRIM_THRESHOLD, 1 << 20);
    vol.start(argv[1], argv[2], argv[3]);
    if (argc == 5 && string(argv[4]) == "--list") {
        for (const auto &[p, f] : vol.listing())
            if (!f.dir)
                printf("%llu %s\n", (unsigned long long)f.size, p.c_str() + 1);
        return fflush(stdout) ? 1 : 0;
    }
    if (argc == 6 && string(argv[4]) == "--cat") {
        auto f = vol.find(argv[5]);
        require(f && !f->dir, "missing virtual file");
        bytes buf(1 << 20);
        for (u64 off = 0; off < f->size;) {
            int n = vol.readfile(*f, buf.data(), buf.size(), off);
            require(n > 0 && fwrite(buf.data(), 1, n, stdout) == (size_t)n, "output error");
            off += n;
        }
        vol.printstats();
        return fflush(stdout) ? 1 : 0;
    }
    require(argc == 5, "invalid options");
    // Mark the live initrd storage process for systemd shutdown ordering (see ROOT_STORAGE_DAEMONS).
    if (string(argv[4]) == "/run/archiso/media-view")
        argv[0][0] = '@';
    fuse_operations op{};
    op.getattr = getattr_cb;
    op.readdir = list_cb;
    op.open = open_cb;
    op.read = read_cb;
    // Idle timer: after DELAY_MEDIA_IDLE_S seconds (20) without a read the cache is given back. The next
    // read decodes its block again (about 0.1-0.3 s for 16 MiB); what the kernel already holds is not asked for.
    long idle = 20;
    if (const char *s = getenv("DELAY_MEDIA_IDLE_S"))
        idle = std::clamp<long>(strtol(s, nullptr, 10), 0, 3600);
    if (idle > 0)
        std::thread([idle] {
            for (;;) {
                sleep(5);
                std::lock_guard<std::mutex> hold(vol_lock);
                if (last_read && time(nullptr) - last_read >= idle) {
                    vol.drop();
                    last_read = 0;
                }
            }
        }).detach();
    char opt[] = "ro,allow_other,default_permissions,noexec,nodev,nosuid";
    char arg0[] = "delay-media", arg1[] = "-f", arg2[] = "-s", arg3[] = "-o";
    char *args[] = {arg0, arg1, arg2, arg3, opt, argv[4], nullptr};
    return fuse_main(6, args, &op, nullptr);
} catch (const std::exception &e) {
    fprintf(stderr, "DelayOS media error: %s\n", e.what());
    return 1;
}

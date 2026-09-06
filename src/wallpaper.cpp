#include "wallpaper.h"

#include "xdg-shell-client-protocol.h"
#include <wayland-client.h>

#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace
{
// Around fifteen redraws a second is plenty: the field evolves over
// tens of seconds, and the wallpaper should cost almost nothing.
auto constexpr redraw_ms = 66;

// Streamline look. Seeds sit on a jittered grid so the pattern reads
// as flow, not as a grid; each line is integrated a fixed number of
// short steps through the field.
auto constexpr seed_spacing = 48;
auto constexpr line_steps = 70;
auto constexpr step_px = 2.0;

// Two buffers: the compositor may still be reading the one on screen
// while the next frame is drawn into the other.
struct Buffer
{
    wl_buffer* buffer = nullptr;
    std::uint32_t* pixels = nullptr;
    bool busy = false;
};

// Everything the client-side callbacks need, threaded through the
// listeners as their user_data pointer. Wayland's C API has no
// closures, so this struct plays the role of `this`.
struct Client
{
    SharedField const* shared = nullptr;

    wl_display* display = nullptr;
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    xdg_wm_base* wm_base = nullptr;

    wl_surface* surface = nullptr;
    xdg_surface* xsurface = nullptr;
    xdg_toplevel* toplevel = nullptr;

    // Size requested by the latest toplevel configure, and the size the
    // current buffers actually have. They differ until the ack.
    int pending_width = 0;
    int pending_height = 0;
    int width = 0;
    int height = 0;
    bool configured = false;
    bool closed = false;

    Buffer buffers[2];
    std::uint8_t* pool_map = nullptr;
    std::size_t pool_size = 0;
};

void buffer_release(void* data, wl_buffer* /*buffer*/)
{
    static_cast<Buffer*>(data)->busy = false;
}

wl_buffer_listener const buffer_listener{buffer_release};

void destroy_buffers(Client& c)
{
    for (auto& b : c.buffers)
    {
        if (b.buffer)
            wl_buffer_destroy(b.buffer);
        b = Buffer{};
    }
    if (c.pool_map)
        munmap(c.pool_map, c.pool_size);
    c.pool_map = nullptr;
}

bool create_buffers(Client& c, int width, int height)
{
    destroy_buffers(c);

    auto const stride = width * 4;
    auto const frame = static_cast<std::size_t>(stride) * height;
    c.pool_size = frame * 2;

    // An anonymous in-memory file, shared with the compositor through
    // its fd: this is what "shared memory buffer" concretely means.
    auto const fd = memfd_create("derive-wallpaper", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, c.pool_size) < 0)
        return false;

    c.pool_map = static_cast<std::uint8_t*>(
        mmap(nullptr, c.pool_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
    if (c.pool_map == MAP_FAILED)
    {
        c.pool_map = nullptr;
        close(fd);
        return false;
    }

    auto* const pool = wl_shm_create_pool(c.shm, fd, c.pool_size);
    for (auto i = 0; i < 2; ++i)
    {
        c.buffers[i].pixels =
            reinterpret_cast<std::uint32_t*>(c.pool_map + i * frame);
        c.buffers[i].buffer = wl_shm_pool_create_buffer(
            pool, i * frame, width, height, stride, WL_SHM_FORMAT_XRGB8888);
        wl_buffer_add_listener(c.buffers[i].buffer, &buffer_listener, &c.buffers[i]);
    }
    // The buffers keep the pool's storage alive; the handles can go.
    wl_shm_pool_destroy(pool);
    close(fd);

    c.width = width;
    c.height = height;
    return true;
}

// Additive plot: lines brighten what is under them, so crossings glow
// slightly, which is what makes the texture read as depth.
void plot(std::uint32_t* px, int width, int height, int x, int y, int add)
{
    if (x < 0 || y < 0 || x >= width || y >= height)
        return;
    auto& p = px[y * width + x];
    auto const r = std::min(255u, ((p >> 16) & 0xffu) + add);
    auto const g = std::min(255u, ((p >> 8) & 0xffu) + add);
    auto const b = std::min(255u, (p & 0xffu) + add + add / 3);
    p = 0xff000000u | (r << 16) | (g << 8) | b;
}

void render(Client& c, std::uint32_t* px)
{
    // Near-black with a hint of blue; the streaks are only a little
    // brighter, so the wallpaper stays a background, not a light show.
    std::fill_n(px, static_cast<std::size_t>(c.width) * c.height, 0xff10131au);

    auto const field = c.shared->field.load();
    if (!field)
        return;
    auto const t = c.shared->t();

    for (auto gy = seed_spacing / 2; gy < c.height; gy += seed_spacing)
        for (auto gx = seed_spacing / 2; gx < c.width; gx += seed_spacing)
        {
            // Deterministic jitter from the cell coordinates, so the
            // seeds hold still between frames and only the field moves.
            auto const h = static_cast<std::uint32_t>(gx) * 73856093u ^
                           static_cast<std::uint32_t>(gy) * 19349663u;
            Vec2 pos{gx + (h % 29) - 14.0, gy + (h / 29 % 29) - 14.0};

            for (auto i = 0; i < line_steps; ++i)
            {
                auto const v = field->at(pos, t);
                auto const speed = std::hypot(v.x, v.y);
                if (speed < 1e-6)
                    break;

                // Fixed arc length per step regardless of field
                // strength, so lines have even texture; brightness
                // fades in and out along the line for soft ends.
                pos = pos + v * (step_px / speed);
                auto const glow =
                    static_cast<int>(20 * std::sin(M_PI * i / line_steps));
                plot(px, c.width, c.height,
                     static_cast<int>(std::lround(pos.x)),
                     static_cast<int>(std::lround(pos.y)), glow);
            }
        }
}

void draw_frame(Client& c)
{
    auto* const buf = !c.buffers[0].busy ? &c.buffers[0]
                    : !c.buffers[1].busy ? &c.buffers[1]
                                         : nullptr;
    if (!buf || !c.configured)
        return;

    render(c, buf->pixels);
    buf->busy = true;
    wl_surface_attach(c.surface, buf->buffer, 0, 0);
    wl_surface_damage(c.surface, 0, 0, c.width, c.height);
    wl_surface_commit(c.surface);
}

// --- listeners ---

void registry_global(
    void* data, wl_registry* registry, std::uint32_t name,
    char const* interface, std::uint32_t /*version*/)
{
    auto& c = *static_cast<Client*>(data);
    if (std::strcmp(interface, wl_compositor_interface.name) == 0)
        c.compositor = static_cast<wl_compositor*>(
            wl_registry_bind(registry, name, &wl_compositor_interface, 1));
    else if (std::strcmp(interface, wl_shm_interface.name) == 0)
        c.shm = static_cast<wl_shm*>(
            wl_registry_bind(registry, name, &wl_shm_interface, 1));
    else if (std::strcmp(interface, xdg_wm_base_interface.name) == 0)
        c.wm_base = static_cast<xdg_wm_base*>(
            wl_registry_bind(registry, name, &xdg_wm_base_interface, 1));
}

void registry_global_remove(void*, wl_registry*, std::uint32_t) {}

wl_registry_listener const registry_listener{registry_global, registry_global_remove};

void wm_base_ping(void*, xdg_wm_base* wm_base, std::uint32_t serial)
{
    xdg_wm_base_pong(wm_base, serial);
}

xdg_wm_base_listener const wm_base_listener{wm_base_ping};

void toplevel_configure(
    void* data, xdg_toplevel*, std::int32_t width, std::int32_t height, wl_array*)
{
    auto& c = *static_cast<Client*>(data);
    // Zero means "you pick". The policy pins this window fullscreen, so
    // a real size arrives in practice; the fallback covers the gap.
    c.pending_width = width > 0 ? width : 1280;
    c.pending_height = height > 0 ? height : 720;
}

void toplevel_close(void* data, xdg_toplevel*)
{
    static_cast<Client*>(data)->closed = true;
}

// configure_bounds and wm_capabilities are version 4 and 5 events; we
// bind xdg_wm_base at version 1, so they never arrive.
xdg_toplevel_listener const toplevel_listener{
    toplevel_configure, toplevel_close, nullptr, nullptr};

void xsurface_configure(void* data, xdg_surface* xsurface, std::uint32_t serial)
{
    auto& c = *static_cast<Client*>(data);
    xdg_surface_ack_configure(xsurface, serial);
    if (c.pending_width != c.width || c.pending_height != c.height)
        create_buffers(c, c.pending_width, c.pending_height);
    c.configured = true;
    draw_frame(c);
}

xdg_surface_listener const xsurface_listener{xsurface_configure};
}

Wallpaper::Wallpaper(std::shared_ptr<SharedField> shared) : shared{std::move(shared)}
{
    [[maybe_unused]] auto const r = pipe(wake_fd);
}

Wallpaper::~Wallpaper()
{
    close(wake_fd[0]);
    close(wake_fd[1]);
}

void Wallpaper::stop()
{
    stopping = true;
    [[maybe_unused]] auto const r = write(wake_fd[1], "x", 1);
}

void Wallpaper::operator()(struct wl_display* display)
{
    Client c;
    c.shared = shared.get();
    c.display = display;

    // The standard opening move of every Wayland client: ask the
    // registry what globals exist, bind the ones needed. The roundtrip
    // blocks until the server has answered everything so far.
    auto* const registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &registry_listener, &c);
    wl_display_roundtrip(display);

    if (!c.compositor || !c.shm || !c.wm_base)
        return;

    xdg_wm_base_add_listener(c.wm_base, &wm_base_listener, &c);

    c.surface = wl_compositor_create_surface(c.compositor);
    c.xsurface = xdg_wm_base_get_xdg_surface(c.wm_base, c.surface);
    xdg_surface_add_listener(c.xsurface, &xsurface_listener, &c);
    c.toplevel = xdg_surface_get_toplevel(c.xsurface);
    xdg_toplevel_add_listener(c.toplevel, &toplevel_listener, &c);

    // The title is the handshake with the policy: place_new_window sees
    // it and pins this surface fullscreen, background layer, unfocusable.
    xdg_toplevel_set_title(c.toplevel, wallpaper_name);
    xdg_toplevel_set_app_id(c.toplevel, wallpaper_name);

    // Commit with no buffer: "I exist, tell me my configuration."
    wl_surface_commit(c.surface);

    while (!stopping && !c.closed)
    {
        wl_display_dispatch_pending(display);
        wl_display_flush(display);

        pollfd fds[] = {
            {wl_display_get_fd(display), POLLIN, 0},
            {wake_fd[0], POLLIN, 0},
        };
        poll(fds, 2, redraw_ms);

        if (fds[0].revents & POLLIN)
            wl_display_dispatch(display);

        draw_frame(c);
    }

    destroy_buffers(c);
    xdg_toplevel_destroy(c.toplevel);
    xdg_surface_destroy(c.xsurface);
    wl_surface_destroy(c.surface);
    xdg_wm_base_destroy(c.wm_base);
    wl_shm_destroy(c.shm);
    wl_compositor_destroy(c.compositor);
    wl_registry_destroy(registry);
    wl_display_flush(display);
}

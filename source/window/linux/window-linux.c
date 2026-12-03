#include <window/linux/window-linux.h>

internal cwindow_linux_t    windows_data[CORE_CWINDOW_MAX]  = {0};
internal cwindow_t          free_windows[CORE_CWINDOW_MAX]  = {0};
internal cwindow_t          window_count                    = 0;
internal bool               window_manager_initialized      = false;
internal double             frames_per_second               = 0.0;

#define cwindow_is_valid(handle) (handle == CORE_CWINDOW_INVALID || windows_data[handle].state & CORE_CWINDOW_READY == 0)

cwindow_linux_t* cwindow_get(err_t* err, cwindow_t handle) {
    
    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return NULL;
    }

    return &windows_data[handle];

}

cwindow_linux_t* cwindow_get_by_surface(err_t* err, struct wl_surface* surface) {

    if (surface == NULL) { 
        cthrow(err, CORE_PINVALID);
        return NULL;
    }

    for (int w = 0; w < window_count; w++)
        if (windows_data[w].surface == surface)
            return &windows_data[w];

    cthrow(err, CORE_WINNREADY);
    return NULL;

}

/* internal globals defined by wayland implementation files

    wayland-registry.c:
        - registry
        - display
        - compositor

    wayland-seat.c:
        - seat
        - keyboard
        - pointer

    wayland-pointer.c
        - locked_pointer
        - relative_pointer
        - pointer_constraints
        - relative_pointer_manager

    wayland-shm.c
        - shm

    wayland-xdg.c:
        - xdg_wm_base

    wayland-icon.c:
        - icon_manager

*/

#include <window/linux/wayland/wayland-registry.c>

cwindow_t cwindow_create(err_t* err, const char* title, ivec2 size) {

    if (window_manager_initialized == false)  {

        for (cwindow_t w = 0; w < CORE_CWINDOW_MAX; w++)
            free_windows[w] = (CORE_CWINDOW_MAX - 1) - w;

        if ((display = wl_display_connect(NULL)) == NULL) {
            cthrow(err, CORE_DISPCONREF);
            return CORE_CWINDOW_INVALID;
        }

        if ((registry = wl_display_get_registry(display)) == NULL) {
            cthrow(err, CORE_DIPREG);
            return CORE_CWINDOW_INVALID;
        }

        if (wl_registry_add_listener(registry, &registry_listener, NULL) < 0) {
            cthrow(err, CORE_REGADDLIS);
            return CORE_CWINDOW_INVALID;
        }

        wl_display_roundtrip(display);
        wl_display_roundtrip(display);

        if (compositor == NULL || xdg_wm_base == NULL) {
            cthrow(err, CORE_PINVALID);
            return CORE_CWINDOW_INVALID;
        }

        default_cursor_theme        = wl_cursor_theme_load(NULL, 24, shm);
        default_cursor_surface      = wl_compositor_create_surface(compositor);
        struct wl_cursor *cursor    = wl_cursor_theme_get_cursor(default_cursor_theme, "left_ptr");
        
        if (cursor == NULL || cursor->image_count <= 0) {
            cthrow(err, CORE_CURSORINIT);  
            return CORE_CWINDOW_INVALID;
        }
        
        default_cursor_image = cursor->images[0];
        default_cursor_buffer = wl_cursor_image_get_buffer(default_cursor_image);

        wl_surface_attach(default_cursor_surface, default_cursor_buffer, 0, 0);
        wl_surface_damage_buffer(default_cursor_surface, 0, 0, default_cursor_image->width, default_cursor_image->height);
        wl_surface_commit(default_cursor_surface);

        window_manager_initialized = true;

    }
   
    if (window_count >= CORE_CWINDOW_MAX) {
        cthrow(err, CORE_WINMAXC);
        return CORE_CWINDOW_INVALID;
    }

    cwindow_t result = free_windows[CORE_CWINDOW_MAX - ++window_count];
    cwindow_linux_t* window = &windows_data[result];

    *window = (cwindow_linux_t) {
        .handle = result,
        .title  = title,
        .size   = {size[0], size[1]},
        .sizef  = {(float)size[0], (float)size[1]}
    };
    
    window->surface = wl_compositor_create_surface(compositor);
    if (window->surface == NULL) {
        cthrow(err, CORE_CREASURF);
        return CORE_CWINDOW_INVALID;
    }

    window->xdg_surface = xdg_wm_base_get_xdg_surface(xdg_wm_base, window->surface);
    if (window->xdg_surface == NULL) {
        wl_surface_destroy(window->surface);
        cthrow(err, CORE_XDGGETSURF);
        return CORE_CWINDOW_INVALID;
    }

    if (xdg_surface_add_listener(window->xdg_surface, &xdg_surface_listener, window) < 0) {
        xdg_surface_destroy(window->xdg_surface);
        wl_surface_destroy(window->surface);
        cthrow(err, CORE_XDGSADDLIS);
        return CORE_CWINDOW_INVALID;
    }
 
    window->toplevel = xdg_surface_get_toplevel(window->xdg_surface);
    if (window->xdg_surface == NULL) {
        xdg_surface_destroy(window->xdg_surface);
        wl_surface_destroy(window->surface);
        cthrow(err, CORE_XDGGETTL);
        return CORE_CWINDOW_INVALID;
    }

    if (xdg_toplevel_add_listener(window->toplevel, &toplevel_listener, window) < 0) {
        xdg_toplevel_destroy(window->toplevel);
        xdg_surface_destroy(window->xdg_surface);
        wl_surface_destroy(window->surface);
        cthrow(err, CORE_XDGTLADDLIS);
        return CORE_CWINDOW_INVALID;
    }
    
    xdg_toplevel_set_title(window->toplevel, title);
    wl_surface_commit(window->surface);

    if (wl_display_roundtrip(display) < 0) {
        xdg_toplevel_destroy(window->toplevel);
        xdg_surface_destroy(window->xdg_surface);
        wl_surface_destroy(window->surface);
        cthrow(err, CORE_DISPRT);
        return CORE_CWINDOW_INVALID;
    }

    return result;

}

void cwindow_destroy(err_t* err, cwindow_t handle) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return;
    }

    cwindow_linux_t* window = &windows_data[handle];
    if (window->cgraf_cleanup != NULL)  ccatch(err, window->cgraf_cleanup(err, handle),
        cthrow(err, *err);    
    );
    
    xdg_toplevel_destroy(window->toplevel);
    xdg_surface_destroy(window->xdg_surface);
    wl_surface_destroy(window->surface);

    free_windows[CORE_CWINDOW_MAX - window_count] = handle;
    
    (*window) = (cwindow_linux_t) {
        .title = NULL, .size = {0,0},   .sizef = {0.0f,0.0f},
        .state = 0UL,  .surface = NULL, .toplevel = NULL, .xdg_surface = NULL
    };
 
    if (--window_count <= 0) {
        
        ccatch(err, cgraf_deinitialize(err), 
            cthrow(err, *err);
        );

        if (pointer_constraints != NULL) {
            zwp_pointer_constraints_v1_destroy(pointer_constraints);
            pointer_constraints = NULL;
        }

        if (relative_pointer_manager != NULL) {
            zwp_relative_pointer_manager_v1_destroy(relative_pointer_manager);
            relative_pointer_manager = NULL;
        }

        if (default_cursor_surface != NULL) {
            wl_surface_destroy(default_cursor_surface);
            default_cursor_surface = NULL;
        }

        if (default_cursor_theme != NULL) {
            wl_cursor_theme_destroy(default_cursor_theme);
            default_cursor_theme = NULL;
        }

        if (keyboard != NULL) {
            wl_keyboard_release(keyboard);
            keyboard = NULL;
        }

        if (pointer != NULL) {
            wl_pointer_release(pointer);
            pointer = NULL;
        }

        if (seat != NULL) {
            wl_seat_destroy(seat);
            seat = NULL;
        }

        if (shm != NULL) {
            wl_shm_destroy(shm);
            shm = NULL;
        }

        if (xdg_wm_base != NULL) {
            xdg_wm_base_destroy(xdg_wm_base);
            xdg_wm_base = NULL;
        }
        
        if (compositor != NULL) {
            wl_compositor_destroy(compositor);
            compositor = NULL;
        }

        if (registry != NULL) {
            wl_registry_destroy(registry);
            registry = NULL;
        }

        if (display != NULL) {
            wl_display_disconnect(display);
            display = NULL;
        }

        window_manager_initialized = false;

    }

}

void cwindow_update(err_t* err) {

    // @note we have to detect no movement because wayland is poopy
    local_persist vec2 last_axis = {0};

    if (wl_display_dispatch_pending(cwindow_get_display()) < 0) {
        cthrow(err, CORE_DISPDISPAT);
        return;
    }

    local_persist struct timespec last_time = {0, 0};
    local_persist int frame_count = 0;

    struct timespec now;
    timespec_get(&now, TIME_UTC);

    if (last_time.tv_sec == 0 && last_time.tv_nsec == 0)
        last_time = now;

    frame_count++;
    double elapsed = (double)(now.tv_sec - last_time.tv_sec)
                   + (double)(now.tv_nsec - last_time.tv_nsec) * 1e-9;

    if (elapsed >= 1.0) {

        frames_per_second = (double)frame_count / elapsed;
        frame_count = 0;
        last_time = now;
    
    }

    vec2 current_axis = {0};
    cinput_get_mouse_axis(NULL, &current_axis);
    cim_set_mouse_axis((vec2){
        current_axis[0] != last_axis[0] ? current_axis[0] : 0.0f,
        current_axis[1] != last_axis[1] ? current_axis[1] : 0.0f,
    });

    last_axis[0] = current_axis[0];
    last_axis[1] = current_axis[1];

}

double cwindow_get_fps(void) { return frames_per_second; }

void cwindow_get_size(err_t* err, cwindow_t handle, ivec2* out) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return;
    }

    if (out == NULL) {
        cthrow(err, CORE_PINVALID);
        return;
    }    

    (*out)[0] = windows_data[handle].size[0];
    (*out)[1] = windows_data[handle].size[1];

}

void cwindow_get_sizef(err_t* err, cwindow_t handle, vec2* out) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return;
    }

    if (out == NULL) {
        cthrow(err, CORE_PINVALID);
        return;
    }    

    (*out)[0] = windows_data[handle].sizef[0];
    (*out)[1] = windows_data[handle].sizef[1];

}

const char* cwindow_get_title(err_t* err, cwindow_t handle) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return NULL;
    }

    return windows_data[handle].title;

}

bool cwindow_get_fullscreen(err_t* err, cwindow_t handle) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return false;
    }

    return windows_data[handle].state & CORE_CWINDOW_FULLSCREEN != 0;

}

bool cwindow_get_minimized(err_t* err, cwindow_t handle) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return false;
    }

    return windows_data[handle].state & CORE_CWINDOW_MINIMIZED != 0;

}

bool cwindow_get_resized(err_t* err, cwindow_t handle) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return false;
    }

    return windows_data[handle].state & CORE_CWINDOW_RESIZED != 0;

}

bool cwindow_get_closed(err_t* err, cwindow_t handle) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return false;
    }

    return windows_data[handle].state & CORE_CWINDOW_CLOSED != 0;

}

bool cwindow_get_focused(err_t* err, cwindow_t handle) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return false;
    }

    return windows_data[handle].state & CORE_CWINDOW_FOCUSED != 0;

}

bool cwindow_get_mouse_entered(err_t* err, cwindow_t handle) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return false;
    }

    return windows_data[handle].state & CORE_CWINDOW_MOUSE_ENTERED != 0;

}

void cwindow_set_size(err_t* err, cwindow_t handle, ivec2 value) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return;
    }

    windows_data[handle].size[0] = value[0];
    windows_data[handle].sizef[0] = (float)value[0];
    windows_data[handle].size[1] = value[1];
    windows_data[handle].sizef[1] = (float)value[1];

    cwindow_set_resized(err, handle, true);

}

void cwindow_set_title(err_t* err, cwindow_t handle, const char* value) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return;
    }

    if (value == NULL) {
        cthrow(err, CORE_PINVALID);
        return;
    }    

    windows_data[handle].title = value;
    xdg_toplevel_set_title(windows_data[handle].toplevel, value);

}

void cwindow_set_icon(err_t* err, cwindow_t handle, uint8_t* data, uint64_t data_size) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return;
    }

    if (data == NULL || data_size == 0) {
        cthrow(err, CORE_PINVALID);
        return;
    }

}

void cwindow_set_fullscreen(err_t* err, cwindow_t handle, bool value) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return;
    }

    windows_data[handle].state = value 
        ? windows_data[handle].state | CORE_CWINDOW_FULLSCREEN
        : windows_data[handle].state & ~CORE_CWINDOW_FULLSCREEN;
    cwindow_set_resized(err, handle, true);

}

void cwindow_set_minimized(err_t* err, cwindow_t handle, bool value) {
    
    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return;
    }

    windows_data[handle].state = value 
        ? windows_data[handle].state | CORE_CWINDOW_MINIMIZED
        : windows_data[handle].state & ~CORE_CWINDOW_MINIMIZED;
    cwindow_set_resized(err, handle, true);
}

void cwindow_set_resized(err_t* err, cwindow_t handle, bool value) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return;
    }

    windows_data[handle].state = value 
        ? windows_data[handle].state | CORE_CWINDOW_RESIZED
        : windows_data[handle].state & ~CORE_CWINDOW_RESIZED;

}

void cwindow_set_cursor(err_t* err, cwindow_t handle, bool hidden, bool locked) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return;
    }

    windows_data[handle].state = hidden 
        ? windows_data[handle].state | CORE_CWINDOW_MOUSE_HIDDEN
        : windows_data[handle].state & ~CORE_CWINDOW_MOUSE_HIDDEN;

    windows_data[handle].state = locked 
        ? windows_data[handle].state | CORE_CWINDOW_MOUSE_LOCKED
        : windows_data[handle].state & ~CORE_CWINDOW_MOUSE_LOCKED;

    if (locked && locked_pointer == NULL) {

        locked_pointer = zwp_pointer_constraints_v1_lock_pointer(
            pointer_constraints,
            windows_data[handle].surface,
            pointer,
            NULL,
            ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT
        );

        zwp_locked_pointer_v1_add_listener(locked_pointer, &lock_pointer_listener, &windows_data[handle]);

        relative_pointer = zwp_relative_pointer_manager_v1_get_relative_pointer(relative_pointer_manager, pointer);
        zwp_relative_pointer_v1_add_listener(relative_pointer, &relative_pointer_listener, &windows_data[handle]);

    }

    if (!locked && locked_pointer != NULL) {

        zwp_locked_pointer_v1_destroy(locked_pointer);
        zwp_relative_pointer_v1_destroy(relative_pointer);

        locked_pointer = NULL;
        relative_pointer = NULL;

    }

    if (hidden) {
        wl_pointer_set_cursor(pointer, pointer_enter_serial, NULL, 0, 0);
        goto visibility_handled;
    }

    wl_pointer_set_cursor(
        pointer, pointer_enter_serial, 
        default_cursor_surface, 
        default_cursor_image->hotspot_x, 
        default_cursor_image->hotspot_y
    );

visibility_handled:

    wl_display_flush(display);

}

void cwindow_close(err_t* err, cwindow_t handle) {

    if (cwindow_is_valid(handle)) {
        cthrow(err, CORE_WINNREADY);
        return;
    }

    windows_data[handle].state |= CORE_CWINDOW_CLOSED;

}

inline struct wl_display* cwindow_get_display(void)         { return display;       }
inline struct wl_compositor* cwindow_get_compositor(void)   { return compositor;    }
inline struct xdg_wm_base* cwindow_get_xdg_wm_base(void)    { return xdg_wm_base;   }
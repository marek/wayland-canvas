#pragma once

#include <wayland-client.h>
#include "core/handle.h"
#include "viewporter-client-protocol.h"
#include "xdg-activation-v1-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "xdg-session-management-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include "xdg-toplevel-icon-v1-client-protocol.h"

namespace remote::wl {

using CompositorPtr = Handle<wl_compositor, wl_compositor_destroy>;
using SubcompositorPtr = Handle<wl_subcompositor, wl_subcompositor_destroy>;
using ShmPtr = Handle<wl_shm, wl_shm_destroy>;
using SeatPtr = Handle<wl_seat, wl_seat_destroy>;
using WmBasePtr = Handle<xdg_wm_base, xdg_wm_base_destroy>;
using ViewporterPtr = Handle<wp_viewporter, wp_viewporter_destroy>;
using DecorationManagerPtr = Handle<zxdg_decoration_manager_v1, zxdg_decoration_manager_v1_destroy>;
using DataDeviceManagerPtr = Handle<wl_data_device_manager, wl_data_device_manager_destroy>;
using IconManagerPtr = Handle<xdg_toplevel_icon_manager_v1, xdg_toplevel_icon_manager_v1_destroy>;
using SessionManagerPtr = Handle<xdg_session_manager_v1, xdg_session_manager_v1_destroy>;
using ActivationTokenPtr = Handle<xdg_activation_token_v1, xdg_activation_token_v1_destroy>;
using ActivationPtr = Handle<xdg_activation_v1, xdg_activation_v1_destroy>;
using RegistryPtr = Handle<wl_registry, wl_registry_destroy>;

using SurfacePtr = Handle<wl_surface, wl_surface_destroy>;
using SubsurfacePtr = Handle<wl_subsurface, wl_subsurface_destroy>;
using ViewportPtr = Handle<wp_viewport, wp_viewport_destroy>;
using XdgSurfacePtr = Handle<xdg_surface, xdg_surface_destroy>;
using ToplevelPtr = Handle<xdg_toplevel, xdg_toplevel_destroy>;
using PopupPtr = Handle<xdg_popup, xdg_popup_destroy>;
using DecorationPtr = Handle<zxdg_toplevel_decoration_v1, zxdg_toplevel_decoration_v1_destroy>;
using BufferPtr = Handle<wl_buffer, wl_buffer_destroy>;
using PointerPtr = Handle<wl_pointer, wl_pointer_release>;
using KeyboardPtr = Handle<wl_keyboard, wl_keyboard_release>;
using DataDevicePtr = Handle<wl_data_device, wl_data_device_release>;
using DataSourcePtr = Handle<wl_data_source, wl_data_source_destroy>;
using DataOfferPtr = Handle<wl_data_offer, wl_data_offer_destroy>;
using AppSessionPtr = Handle<xdg_session_v1, xdg_session_v1_destroy>;
using ToplevelSessionPtr = Handle<xdg_toplevel_session_v1, xdg_toplevel_session_v1_destroy>;

} // namespace remote::wl

#include "source/mirage_library_stream.hpp"

#include <cstdint>
#include <exception>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <utility>

namespace mycds {

namespace {

struct MirageLibraryStreamState {
    std::shared_ptr<library::ILibraryRandomAccessStream> stream{};
    std::string logicalName{};
    goffset cursor{0};
};

struct MirageLibraryStream {
    GObject parent_instance;
    MirageLibraryStreamState* state;
};

struct MirageLibraryStreamClass {
    GObjectClass parent_class;
};

static const gchar* mirage_lib_stream_get_filename(MirageStream* _self) {
    auto* self = reinterpret_cast<MirageLibraryStream*>(_self);
    if (!self->state) {
        return "";
    }
    return self->state->logicalName.c_str();
}

static gboolean mirage_lib_stream_is_writable(MirageStream* /*_self*/) {
    return FALSE;
}

static gboolean mirage_lib_stream_move_file(
    MirageStream* /*_self*/,
    const gchar* /*new_filename*/,
    GError** error) {
    g_set_error_literal(
        error,
        G_IO_ERROR,
        G_IO_ERROR_NOT_SUPPORTED,
        "MirageLibraryStream is read-only and cannot move files");
    return FALSE;
}

static gssize mirage_lib_stream_read(
    MirageStream* _self,
    void* buffer,
    gsize count,
    GError** error) {
    auto* self = reinterpret_cast<MirageLibraryStream*>(_self);
    if (!self->state || !self->state->stream) {
        g_set_error_literal(
            error,
            G_IO_ERROR,
            G_IO_ERROR_CLOSED,
            "MirageLibraryStream has no backing stream");
        return -1;
    }
    if (count == 0) {
        return 0;
    }
    if (self->state->cursor < 0) {
        g_set_error_literal(
            error,
            G_IO_ERROR,
            G_IO_ERROR_INVALID_ARGUMENT,
            "MirageLibraryStream cursor is negative");
        return -1;
    }

    try {
        const std::size_t bytes_read = self->state->stream->readAt(
            static_cast<std::uint64_t>(self->state->cursor),
            std::span<std::byte>(reinterpret_cast<std::byte*>(buffer), count));
        self->state->cursor += static_cast<goffset>(bytes_read);
        return static_cast<gssize>(bytes_read);
    } catch (const std::exception& ex) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", ex.what());
        return -1;
    } catch (...) {
        g_set_error_literal(
            error,
            G_IO_ERROR,
            G_IO_ERROR_FAILED,
            "Unknown exception reading from MirageLibraryStream");
        return -1;
    }
}

static gssize mirage_lib_stream_write(
    MirageStream* /*_self*/,
    const void* /*buffer*/,
    gsize /*count*/,
    GError** error) {
    g_set_error_literal(
        error,
        G_IO_ERROR,
        G_IO_ERROR_READ_ONLY,
        "MirageLibraryStream is read-only");
    return -1;
}

static gboolean mirage_lib_stream_seek(
    MirageStream* _self,
    goffset offset,
    GSeekType type,
    GError** error) {
    auto* self = reinterpret_cast<MirageLibraryStream*>(_self);
    if (!self->state || !self->state->stream) {
        g_set_error_literal(
            error,
            G_IO_ERROR,
            G_IO_ERROR_CLOSED,
            "MirageLibraryStream has no backing stream");
        return FALSE;
    }

    const std::uint64_t stream_size_u = self->state->stream->size();
    const goffset stream_size = (stream_size_u > static_cast<std::uint64_t>(std::numeric_limits<goffset>::max()))
        ? std::numeric_limits<goffset>::max()
        : static_cast<goffset>(stream_size_u);

    goffset target = 0;
    switch (type) {
        case G_SEEK_SET:
            target = offset;
            break;
        case G_SEEK_CUR:
            if ((offset > 0 && self->state->cursor > std::numeric_limits<goffset>::max() - offset) ||
                (offset < 0 && self->state->cursor < std::numeric_limits<goffset>::min() - offset)) {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Seek overflow");
                return FALSE;
            }
            target = self->state->cursor + offset;
            break;
        case G_SEEK_END:
            if ((offset > 0 && stream_size > std::numeric_limits<goffset>::max() - offset) ||
                (offset < 0 && stream_size < std::numeric_limits<goffset>::min() - offset)) {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Seek overflow");
                return FALSE;
            }
            target = stream_size + offset;
            break;
        default:
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Invalid seek type");
            return FALSE;
    }

    if (target < 0) {
        g_set_error_literal(
            error,
            G_IO_ERROR,
            G_IO_ERROR_INVALID_ARGUMENT,
            "Cannot seek before beginning of stream");
        return FALSE;
    }

    self->state->cursor = target;
    return TRUE;
}

static goffset mirage_lib_stream_tell(MirageStream* _self) {
    auto* self = reinterpret_cast<MirageLibraryStream*>(_self);
    return self->state ? self->state->cursor : 0;
}

static void mirage_lib_stream_iface_init(MirageStreamInterface* iface) {
    iface->get_filename = mirage_lib_stream_get_filename;
    iface->is_writable = mirage_lib_stream_is_writable;
    iface->move_file = mirage_lib_stream_move_file;
    iface->read = mirage_lib_stream_read;
    iface->write = mirage_lib_stream_write;
    iface->seek = mirage_lib_stream_seek;
    iface->tell = mirage_lib_stream_tell;
}

GType mirage_library_stream_get_type();

G_DEFINE_TYPE_WITH_CODE(
    MirageLibraryStream,
    mirage_library_stream,
    G_TYPE_OBJECT,
    G_IMPLEMENT_INTERFACE(MIRAGE_TYPE_STREAM, mirage_lib_stream_iface_init))

static void mirage_library_stream_init(MirageLibraryStream* self) {
    self->state = nullptr;
}

static void mirage_library_stream_finalize(GObject* gobject) {
    auto* self = reinterpret_cast<MirageLibraryStream*>(gobject);
    delete self->state;
    self->state = nullptr;
    G_OBJECT_CLASS(mirage_library_stream_parent_class)->finalize(gobject);
}

static void mirage_library_stream_class_init(MirageLibraryStreamClass* klass) {
    G_OBJECT_CLASS(klass)->finalize = mirage_library_stream_finalize;
}

struct OpenerBridge {
    LibraryStreamOpener opener{};
};

static MirageStream* open_virtual_stream_cb(
    const gchar* filename,
    gpointer user_data,
    GError** error) {
    auto* bridge = static_cast<OpenerBridge*>(user_data);
    if (!bridge || !bridge->opener || !filename) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Invalid virtual stream opener");
        return nullptr;
    }
    try {
        auto stream = bridge->opener(std::string_view(filename));
        if (!stream) {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "Stream not found: '%s'", filename);
            return nullptr;
        }
        return mirage_library_stream_new(std::move(stream), std::string(filename));
    } catch (const std::exception& ex) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", ex.what());
        return nullptr;
    } catch (...) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Unknown exception opening virtual stream");
        return nullptr;
    }
}

static gchar* resolve_data_file_cb(
    const gchar* filename,
    const gchar* /*path*/,
    gpointer /*user_data*/) {
    if (!filename) {
        return nullptr;
    }
    // Preserve logical name as referenced in the descriptor; the virtual opener
    // validates existence and resolves within the library's disc namespace.
    return g_strdup(filename);
}

static void destroy_opener_bridge(gpointer data) {
    delete static_cast<OpenerBridge*>(data);
}

} // namespace

MirageStream* mirage_library_stream_new(
    std::shared_ptr<library::ILibraryRandomAccessStream> stream,
    std::string logical_name) {
    auto* obj = static_cast<MirageLibraryStream*>(
        g_object_new(mirage_library_stream_get_type(), nullptr));
    auto* state = new MirageLibraryStreamState{};
    state->logicalName = logical_name.empty() && stream ? stream->logicalName() : std::move(logical_name);
    state->stream = std::move(stream);
    state->cursor = 0;
    obj->state = state;
    return MIRAGE_STREAM(obj);
}

void mirage_context_attach_library_stream_opener(
    MirageContext* context,
    LibraryStreamOpener opener) {
    if (!context) {
        return;
    }
    auto* bridge = new OpenerBridge{std::move(opener)};
    mirage_context_set_input_stream_factory(
        context,
        open_virtual_stream_cb,
        bridge,
        destroy_opener_bridge);
    mirage_context_set_data_file_resolver(
        context,
        resolve_data_file_cb,
        nullptr,
        nullptr);
}

} // namespace mycds

#pragma once

#include "library/random_access_stream.hpp"
#include "source/local_file_stream.hpp"

#include <memory>
#include <string>

#include <mirage/mirage.h>

namespace mycds {

/// Wraps a stateless ILibraryRandomAccessStream as a read-only libMirage MirageStream.
/// The returned GObject has refcount 1 and must be released with g_object_unref().
MirageStream* mirage_library_stream_new(
    std::shared_ptr<library::ILibraryRandomAccessStream> stream,
    std::string logical_name = {});

/// Attaches a LibraryStreamOpener to a MirageContext so both descriptor loading
/// and companion data-file resolution (.bin/.flac/.wav/.cdt) operate through the
/// virtual stream provider without touching the local OS filesystem.
void mirage_context_attach_library_stream_opener(
    MirageContext* context,
    LibraryStreamOpener opener);

} // namespace mycds

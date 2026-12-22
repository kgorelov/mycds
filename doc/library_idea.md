# Library

I want mycds to support multiple libraries: local libraries (on internal or external HDDs) and cloud libraries.

Even thouhg the file/object layout and filesystem/cloud APIs may differ, the logical library interface must stay the same.

The main goal of this Milestone is to develop such API and support local library.


## Requirements

Entities (Logical Structure):
  - Library Info
    - Library type
    - Specific library data (device, path, or cloud/bucket...)
  - Disc
    - Meta info: (CDDB info)
      - Formats (curently we support only CD audio CDDA, but later )
      - Title
      - Performer
      - Year
    - Tracks info: (for each track)
      - track meta:
        - track number
        - title
      - track start
      - track length
    - Disc Data
      The API must provide a way to read the disc data from any given offset.
      It must play well with libmirage (see io_abstraction.md).
    - Disc Cover Images
  - Playlist
    A list of (disc, track) pairs. We must come up with a way to identify a disc in the library.


File/Object disc layout: is a subject to challenge
  - Disc Image file
  - TOC / CUE files
  - CDDB record
  - Cover Image

Speed requirements:
  - The library must be easy/quick to scan
  - Scanned meta must be cached locally (~/.cache/mycds/library/<library_id>/...)
  - There must be a quick way to get meta data for discs missing in the cache
    For example, first get a list of discs, then fetch info for missing discs from the lirary)
    Will be crazy useful for remote libraries.

Out of scope:
  - caching library disc data
    we consider local libraries fast enough and remote libraries will provide caching and pre-fetching on the library level.


## Putting things info the library

Local libraries are usully local to the user. Remote libraries on the other hand can be shared among many users.
This suggests that changing the library must be transactional. There should be a staging area inside the library where all the changes go to and then the user commits the change.




## Library API
This is not an extensive API description, it's just an idea of what it should look like

  - List Discs
  - Get disc meta info
  - Get disc cover image
  - Get disc inlay images
  - Get disc cover thumbnails
  - Get disc inlay thumbnails
  - Read disc data (specifying format, from offset)
  - List playlists
  - Get playlist
  - Create Disc
  - Write disc data
  - Write disc meta (well... I'm not sure whether the user should be able to write CUE or TOC or both directly or whether the library must take a data structure and generate a TOC or CUE inside or maybe even some other file format)
  - Write disc cover image (and thumbnails)
  - Write disc inlay images (and thumbnails)
  - Commit changes



## Proposed structure on the file system for the local library
This is not an extensive local library layout description, subject to challenge and change as needed.

/Band
  /Album
    /disc.img
    /disk.flac
    /disc.cue
    /disc.toc
    /cover.jpg

/Playlists
  /playlist_name.json

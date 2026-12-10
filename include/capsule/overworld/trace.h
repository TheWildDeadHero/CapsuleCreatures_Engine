/// @file
/// The field's stage trace (D-36 §3.2 step F0): a test records, frame by frame, which stages of a field host ran
/// and in what order, so moving a host's frame onto the engine's runner can be checked stage for stage.
///
/// A host marks each stage where it runs (CAPSULE_FIELD_MARK) and closes its frame (CAPSULE_FIELD_END_FRAME); a test
/// names its scenarios (CAPSULE_FIELD_SECTION). All three expand to nothing unless the translation unit is compiled
/// with CAPSULE_FIELD_TRACE defined, which only traced test programs do: no game or library build pays for them.
///
/// The recorder writes to the file the environment variable CAPSULE_FIELD_TRACE names (nothing when it is unset).
/// One line per run of identical frames: the number of frames, then the frame's stages in order. A section starts
/// with a line `# <name>`.
#pragma once

#if defined(CAPSULE_FIELD_TRACE)

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace capsule::overworld::trace
{

constexpr int kMaxFrameChars = 1024;   ///< Longest frame line (its stages' names and separators).
constexpr char kSeparator = ' ';       ///< Between the count and the stages, and between stages.
constexpr char kSectionMark = '#';     ///< Starts a section's line.
constexpr const char* kFileVariable = "CAPSULE_FIELD_TRACE";   ///< The environment variable naming the file.
constexpr const char* kOverflow = "...";   ///< Ends a frame whose stages did not fit.

/// The trace's state for the whole program (one instance, function-local; written out when the program ends).
class Recorder
{
public:
   Recorder() = default;
   Recorder(const Recorder&) = delete;
   Recorder& operator=(const Recorder&) = delete;

   /// Writes the last run of frames and closes the file.
   ~Recorder()
   {
      flush();
      if (out_ != nullptr)
      {
         std::fclose(out_);
      }
   }

   /// Adds a stage to the frame under way.
   /// @param stage  its name
   void mark(const char* stage)
   {
      if (!enabled())
      {
         return;
      }
      const int length = static_cast<int>(std::strlen(stage));
      // The stage and its separator, with room left for the overflow mark and the terminator
      const int needed = length + 1;
      const int room = kMaxFrameChars - static_cast<int>(std::strlen(kOverflow)) - 1;
      if (overflow_ || frame_length_ + needed > room)
      {
         overflow_ = true;
         return;
      }
      frame_[frame_length_++] = kSeparator;
      std::memcpy(frame_ + frame_length_, stage, static_cast<std::size_t>(length));
      frame_length_ += length;
      frame_[frame_length_] = '\0';
   }

   /// Closes the frame under way: counted with the frames before it when they are the same, else it starts a run.
   void end_frame()
   {
      if (!enabled())
      {
         return;
      }
      if (overflow_)
      {
         std::strcat(frame_, kOverflow);
      }
      if (repeats_ != 0 && std::strcmp(frame_, last_) == 0)
      {
         ++repeats_;
      }
      else
      {
         flush();
         std::memcpy(last_, frame_, static_cast<std::size_t>(kMaxFrameChars));
         repeats_ = 1;
      }
      frame_[0] = '\0';
      frame_length_ = 0;
      overflow_ = false;
   }

   /// Starts a named section: the frames before it are written first.
   /// @param name  the scenario's name
   void section(const char* name)
   {
      if (!enabled())
      {
         return;
      }
      flush();
      std::fprintf(out_, "%c%c%s\n", kSectionMark, kSeparator, name);
   }

private:
   /// Opens the file the first time; false when no file is named or it cannot be opened.
   bool enabled()
   {
      if (!opened_)
      {
         opened_ = true;
         const char* path = std::getenv(kFileVariable);
         out_ = path != nullptr ? std::fopen(path, "w") : nullptr;
      }
      return out_ != nullptr;
   }

   /// Writes the run of identical frames under way, if any.
   void flush()
   {
      if (out_ != nullptr && repeats_ != 0)
      {
         std::fprintf(out_, "%u%s\n", static_cast<unsigned>(repeats_), last_);
      }
      repeats_ = 0;
   }

   std::FILE* out_ = nullptr;          ///< The trace's file, or nullptr.
   bool opened_ = false;               ///< The file was looked for.
   char frame_[kMaxFrameChars] = {};   ///< The frame under way (each stage after a separator).
   int frame_length_ = 0;              ///< Its length.
   bool overflow_ = false;             ///< Its stages did not all fit.
   char last_[kMaxFrameChars] = {};    ///< The frame of the run under way.
   uint32_t repeats_ = 0;              ///< Frames in that run (0: none).
};

/// The program's recorder (one across translation units: an inline function's static).
/// @return it
inline Recorder& recorder()
{
   static Recorder r;
   return r;
}

}   // namespace capsule::overworld::trace

/// Marks a stage of the frame under way.
#define CAPSULE_FIELD_MARK(stage) ::capsule::overworld::trace::recorder().mark(stage)
/// Closes the frame under way.
#define CAPSULE_FIELD_END_FRAME() ::capsule::overworld::trace::recorder().end_frame()
/// Starts a named section (a test's scenario).
#define CAPSULE_FIELD_SECTION(name) ::capsule::overworld::trace::recorder().section(name)

#else

/// Marks a stage of the frame under way (nothing: the trace is not compiled in).
#define CAPSULE_FIELD_MARK(stage) ((void)0)
/// Closes the frame under way (nothing: the trace is not compiled in).
#define CAPSULE_FIELD_END_FRAME() ((void)0)
/// Starts a named section (nothing: the trace is not compiled in).
#define CAPSULE_FIELD_SECTION(name) ((void)0)

#endif

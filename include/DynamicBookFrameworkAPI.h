#pragma once

// Dynamic Book Framework 2 - public API for SKSE plugins.
// Copy this one header into your plugin; no library or other header is needed.
//
//     #include "DynamicBookFrameworkAPI.h"
//
//     // in your SKSE message listener, at kPostPostLoad (or later; not kPostLoad, the framework
//     // starts answering during kPostLoad):
//     DBF_API::Request request;
//     SKSE::GetMessagingInterface()->Dispatch(DBF_API::kRequestMessage, &request, sizeof(request),
//                                             DBF_API::kPluginName);
//     if (auto* dbf = request.api) {  // nullptr: not installed, or older than this header
//         dbf->AppendText(journalID, "<p>Day 3. The road to Whiterun.</p>");
//     }
//
// Text is book HTML, UTF-8: the format of book descriptions in the Creation Kit (<p align>, <font
// face size color>, <b> <i> <u>, <img src width height>, [pagebreak]). Reading gives back the same
// format, with vanilla font names.
//
// Threads: every function may be called from any thread. Changes to the book that is open on screen
// are applied by the game's main thread on its next frame; changes to other books are immediate.
// Pages are 0-based and count single pages (a spread shows two). Versioned: within major version 1
// only additions are made, at the end of the interface.

#include <cstddef>
#include <cstdint>

namespace DBF_API
{
    inline constexpr std::uint32_t kVersion = 10;  // 10: PickPage, PageForSlot (drawing on pages), 2: KeepFillHints, 3: page pictures, 4: book codex, 5: marks with their own fonts, 6: SetBookCodex2, 7: picture layers, 8: book menu add-ons, 9: add-on interfaces on the menu, formats from add-ons
    inline constexpr const char*   kPluginName = "DynamicBookFramework";
    inline constexpr std::uint32_t kRequestMessage = 0x44424632;  // 'DBF2'

    class IFramework1;

    // Sent with SKSE's messaging interface; answered before Dispatch returns.
    struct Request
    {
        std::uint32_t version{ kVersion };  // the version your code was written for
        IFramework1*  api{ nullptr };       // filled in by Dynamic Book Framework
    };

    // A letter drawn on a page picture (version 3), in the picture's own pixels.
    struct PageMark
    {
        float         x{ 0 };
        float         y{ 0 };
        float         width{ 0 };
        float         height{ 0 };
        std::uint32_t letter{ 0 };  // Unicode (BMP)
    };

    // A letter drawn on a page picture in a font and colour of its own (version 5).
    struct PageMark2
    {
        float         x{ 0 };
        float         y{ 0 };
        float         width{ 0 };
        float         height{ 0 };
        std::uint32_t letter{ 0 };          // Unicode (BMP)
        std::int32_t  font{ 0 };            // index into the fonts given with the picture
        std::uint32_t color{ 0xFFFFFFFF };  // 0xRRGGBB; 0xFFFFFFFF: the picture's colour
    };

    // An image drawn over a page picture (version 7): a_image (as ShowPagePicture's) fitted into the
    // rectangle x, y, width, height, in the picture's own pixels; layers are drawn in order, then the marks.
    struct PictureLayer
    {
        const char* image{ nullptr };
        float       x{ 0 };
        float       y{ 0 };
        float       width{ 0 };
        float       height{ 0 };
    };

    enum class Access : std::int32_t
    {
        kDefault = -1,  // no per-book setting: the player's ini decides
        kEditable = 0,  // change anything
        kAppend = 1,    // the book's original text is locked; writing after it is allowed
        kReadOnly = 2,
    };

    enum class Event : std::int32_t
    {
        kBookOpened,
        kBookClosed,
        kWritingStarted,
        kWritingStopped,
        kBookChanged,       // the player changed the book (sent when writing stops; not for API changes)
        kBookmarksChanged,  // a bookmark was added or removed
        kFillEnter,         // fill-in: the player pressed Enter with letters typed (judge them)
        kFillDone,          // fill-in: Enter with every blank solved (finish the puzzle)
    };

    // Called on the game's main thread. The same events reach Papyrus as mod events named
    // "DBF_BookOpened", "DBF_BookClosed", "DBF_WritingStarted", "DBF_WritingStopped",
    // "DBF_BookChanged", "DBF_BookmarksChanged", "DBF_FillEnter", "DBF_FillDone" (sender: the book).
    using Listener = void (*)(Event a_event, std::uint32_t a_book, void* a_user);

    // Version 9: the cursor (a_x, a_y: 0-1 of the screen, from the top left) is over an add-on's own
    // interface on the book menu. Called on ANY THREAD (input and UI): keep it quick, lock what it reads.
    using OverlayHitTest = bool (*)(float a_x, float a_y, void* a_user);

    // Version 10: a point of the open book's pages (PickPage).
    struct PagePoint
    {
        std::int32_t side{ -1 };   // 0 left page, 1 right page (a note: 0)
        std::int32_t slot{ -1 };   // the page image (0-3) showing that side: the page movie's
                                   // BookMenu.BookMenuInstance.Slots[slot] (a clip; its PageTextField is the text)
        float        u{ 0 }, v{ 0 };    // 0-1 across the page's render target
        float        fx{ 0 }, fy{ 0 };  // across the text area: 0-1 is the text field (Slots[slot] at x = fx *
                                        // PageTextField._width, y = fy * BookMenuInstance.iMaxPageHeight); beyond: the margins
        bool         inText{ false };   // inside the text area
    };

    // Version 8: a book menu add-on (e.g. Side Notes: notes and codices laid on any book). Implemented by the
    // add-on, registered once (RegisterAddon, at kPostLoad or later); the framework calls it from the book
    // menu: the book's events, input, the page images it draws, writing on what it shows. Every call is on
    // the main / UI thread unless marked. Defaults: nothing taken, nothing drawn.
    class IBookAddon
    {
    public:
        virtual void OnBookClosing() {}  // the book's first kHide, while it can still redraw its pages
        virtual void OnBookClosed() {}   // the session closed
        virtual void OnMenuGone() {}     // the menu is removed: anything attached to its model goes now
        virtual void OnClosingSwing() {}  // the book starts closing: what lies on it swings away
        virtual void OnPageTurn() {}     // the spread changes (a spare page image is needed for the turn)
        virtual void OnFrame(float) {}   // every frame of the open book
        virtual void OnNoteRead(void*) {}  // a vanilla note has opened (its RE::NiAVObject*, e.g. its pose)

        virtual bool OnMouse(bool, bool) { return false; }  // INPUT THREAD: (right button, Shift) pressed; true: taken
        virtual bool TakesClick() { return false; }         // a plain click on the book; true: taken
        virtual bool TakesKey(void*) { return false; }      // INPUT THREAD: an RE::InputEvent*; true: keys go to the add-on's edit

        // The page image of a_slot (0-3) as the add-on draws it (HTML for the page's text field; its own
        // buffer, valid until the next call); nullptr: not the add-on's.
        virtual const char16_t* SlotHtml(std::int32_t) { return nullptr; }
        // The book's page a_page (0-3) draws plain paper while the add-on shows its image a_image.
        virtual bool CoversPage(std::int32_t /*a_page*/, std::int32_t /*a_image*/, std::int32_t /*a_renderTargets*/) { return false; }

        // Writing (Enter with what the add-on shows lying on the book): the framework's editor in a slot of
        // the add-on's (BeginSlotEdit), its keys, formats, undo and copy/paste.
        virtual bool WantsWriting() { return false; }
        virtual bool StartWriting() { return false; }
        virtual void StopWriting() {}
        virtual void OnOverflow() {}  // the edited text no longer fits its page
        virtual void RestoreDraft(const char* /*a_html*/, std::size_t /*a_caret*/) {}  // undo / redo: put this in the edit
        virtual bool IsWriting() { return false; }  // ANY THREAD

        // Codices (SetBookCodex*, forwarded to the add-on that browses them: Side Notes). true: taken.
        virtual bool SetCodex(const char* /*a_id*/, const char* /*a_model*/, const char* /*a_image*/, float /*a_width*/, float /*a_height*/,
            const PictureLayer* /*a_layers*/, std::int32_t /*a_layerCount*/, const PageMark2* /*a_marks*/, std::int32_t /*a_count*/,
            const char* const* /*a_fonts*/, std::int32_t /*a_fontCount*/, std::uint32_t /*a_color*/, bool /*a_relevant*/)
        {
            return false;
        }
        virtual void RemoveCodex(const char* /*a_id*/) {}  // nullptr: all

    protected:
        ~IBookAddon() = default;
    };

    class IFramework1
    {
    public:
        [[nodiscard]] virtual std::uint32_t Version() const = 0;

        // --- book text (a_book: FormID of a book form) ---------------------------------------
        // Copies the text into a_out (NUL-terminated, cut to a_size) and returns its full length in
        // bytes without the NUL: call with a_out = nullptr first to get the size. 0 = not a book.
        virtual std::size_t GetText(std::uint32_t a_book, char* a_out, std::size_t a_size) const = 0;
        virtual std::size_t GetPlainText(std::uint32_t a_book, char* a_out, std::size_t a_size) const = 0;
        // false: not a book.
        virtual bool SetText(std::uint32_t a_book, const char* a_html) = 0;
        // Adds to the end of the book, as a new paragraph when the book does not end with one.
        virtual bool AppendText(std::uint32_t a_book, const char* a_html) = 0;
        // Back to the book's original text.
        virtual bool               ResetBook(std::uint32_t a_book) = 0;
        [[nodiscard]] virtual bool IsEdited(std::uint32_t a_book) const = 0;

        // --- who may write (stored in the save game) -------------------------------------------
        [[nodiscard]] virtual Access GetAccess(std::uint32_t a_book) const = 0;  // the per-book setting
        virtual bool                 SetAccess(std::uint32_t a_book, Access a_access) = 0;
        // The player can write in it now (per-book setting, else the ini; hardcore mode still writes).
        [[nodiscard]] virtual bool CanWrite(std::uint32_t a_book) const = 0;

        // --- the open book ---------------------------------------------------------------------
        [[nodiscard]] virtual std::uint32_t GetOpenBook() const = 0;  // 0 = none
        [[nodiscard]] virtual bool          IsWriting() const = 0;
        [[nodiscard]] virtual std::int32_t  GetPage() const = 0;       // left page of the spread, -1 = none
        [[nodiscard]] virtual std::int32_t  GetPageCount() const = 0;  // -1 = none
        // Turns the open book to a page, with the normal page-turn animation (stops writing).
        virtual bool TurnToPage(std::int32_t a_page) = 0;
        virtual bool StartWriting() = 0;
        virtual bool StopWriting() = 0;

        // --- bookmarks (stored in the save game) -------------------------------------------------
        // A bookmark marks a passage of text, so it stays with it when pages move. Sorted by position
        // in the book; indexes change when bookmarks are added or removed.
        [[nodiscard]] virtual std::int32_t GetBookmarkCount(std::uint32_t a_book) const = 0;
        // Copies the label like GetText (returns its length). a_page: the page it is on when the book
        // is open, else -1. a_color: 0xRRGGBB, 0 = your default. Pointers may be nullptr.
        virtual std::size_t GetBookmark(std::uint32_t a_book, std::int32_t a_index, char* a_label, std::size_t a_size, std::int32_t* a_page,
            std::uint32_t* a_color) const = 0;
        // Marks a page of the open book (a_page -1: the left page of the spread). A page that already
        // has a bookmark keeps it. Returns the bookmark's index, -1: the book is not open.
        virtual std::int32_t AddBookmark(std::uint32_t a_book, std::int32_t a_page, const char* a_label, std::uint32_t a_color) = 0;
        virtual bool         RemoveBookmark(std::uint32_t a_book, std::int32_t a_index) = 0;
        // Turns the open book to a bookmark (page-turn animation).
        virtual bool GoToBookmark(std::int32_t a_index) = 0;

        // --- creating books ----------------------------------------------------------------------
        // MAIN THREAD ONLY (an SKSE task). A new, empty book that looks like a_template (a book form:
        // model, weight, value, sounds, keywords, tome or note), titled a_title (UTF-8). It belongs to
        // the save game: kept by the game's save, restored by the framework on load, never removed.
        // Returns its FormID (0xFF......), or 0. Add it to an inventory yourself (AddObjectToContainer).
        virtual std::uint32_t      CreateBook(std::uint32_t a_template, const char* a_title) = 0;
        virtual bool               SetBookTitle(std::uint32_t a_book, const char* a_title) = 0;  // created books only, main thread
        [[nodiscard]] virtual bool IsCreatedBook(std::uint32_t a_book) const = 0;

        // --- fill-in-the-blanks (puzzles; docs/Design.md 10g), MAIN THREAD ONLY -------------------
        // Shows a_html on the open book a_book; every '_' is a blank the player types into (letters
        // arrive upper case, drawn in a_letterFont, e.g. "$HandwrittenFont"; nullptr: the blank's
        // font). Nothing shown is saved into the book. Keys go to the blanks until FinishFill.
        // On Enter you get kFillEnter: read GetFillTyped, call JudgeFill (one bool per typed letter:
        // right ones stay, wrong ones vanish), optionally ShowFillHints (shown until the player types
        // again). With every blank solved, Enter sends kFillDone. Slots are numbered in reading order.
        // A page that fits on one book page is centred vertically. Tip: give the blanks some letter
        // spacing (<font letterspacing='4'>) or they run together into one line.
        virtual bool               BeginFill(std::uint32_t a_book, const char* a_html, const char* a_letterFont) = 0;
        [[nodiscard]] virtual std::int32_t GetFillSlotCount() const = 0;  // -1: no fill-in
        virtual bool               RevealFill(std::int32_t a_slot, std::uint32_t a_letter) = 0;  // given, solved
        // Copies up to a_max typed guesses (slot, letter); returns how many there are.
        virtual std::int32_t GetFillTyped(std::int32_t* a_slots, std::uint32_t* a_letters, std::int32_t a_max) const = 0;
        virtual bool         JudgeFill(const bool* a_right, std::int32_t a_count) = 0;
        virtual bool         ShowFillHints(const std::int32_t* a_slots, const std::uint32_t* a_letters, std::int32_t a_count) = 0;
        [[nodiscard]] virtual bool IsFillComplete() const = 0;
        // Ends it: a_keepHtml becomes the book's stored text (saved with the game), nullptr: the book
        // shows its own text again.
        virtual bool FinishFill(const char* a_keepHtml) = 0;

        // --- events ----------------------------------------------------------------------------
        virtual void AddListener(Listener a_listener, void* a_user) = 0;
        virtual void RemoveListener(Listener a_listener, void* a_user) = 0;

        // --- version 2 ---------------------------------------------------------------------------
        // Fill-in, MAIN THREAD ONLY: hints that stay shown (faded ink) until their blank is solved;
        // typing does not clear them (ShowFillHints' last only until the next letter). Adds to the
        // ones already kept. An easier mode: a found letter's other places stay visible.
        virtual bool KeepFillHints(const std::int32_t* a_slots, const std::uint32_t* a_letters, std::int32_t a_count) = 0;

        // --- version 3 ---------------------------------------------------------------------------
        // Page pictures, MAIN THREAD ONLY, on the open book: a_image (a texture path the game can
        // load, e.g. "Textures/Interface/MyMod/Key.png"; a_width x a_height pixels) fitted into a page
        // of the spread (a_side 0: left, or the note's page; 1: right), drawn over its text, with
        // a_marks: letters written in a_font (a font name, e.g. "$HandwrittenFont"; nullptr: the
        // handwriting) and a_color (0xRRGGBB) into their spots. a_backdrop: on a sheet of paper (a note
        // laid on the page). Shown until hidden, the page turns or the book closes; nothing is saved.
        virtual bool ShowPagePicture(std::int32_t a_side, const char* a_image, float a_width, float a_height, const PageMark* a_marks,
            std::int32_t a_count, const char* a_font, std::uint32_t a_color, bool a_backdrop) = 0;
        // -1: every page. While a page note is there (it shows the right page), the picture stays until the note has left.
        virtual bool               HidePagePicture(std::int32_t a_side) = 0;  // -1: every page
        [[nodiscard]] virtual bool HasPagePicture(std::int32_t a_side) const = 0;

        // A note model laid on the open book's right page, swinging on and off (MAIN/UI THREAD): a_model the
        // model a note shows when read (its inventory model, e.g. Clutter\\Books\\Note01\\Note01.nif). Its paper
        // shows the right page: draw on it with ShowPagePicture(1, ...). a_texture: unused, pass nullptr
        // (kept so v3 callers still build). Gone when the book closes.
        virtual bool               ShowPageNote(const char* a_model, const char* a_texture) = 0;
        virtual bool               HidePageNote() = 0;
        [[nodiscard]] virtual bool HasPageNote() const = 0;

        // --- version 4 ---------------------------------------------------------------------------
        // Codices, MAIN/UI THREAD, on the open book: notes that show a picture, browsed with the
        // player's notes (Shift+click) on whatever book is open, laid on either page. a_id: your name
        // for it (e.g. a script). a_model: the note model it shows (a book's inventory model); its paper
        // shows a_image with a_marks, as ShowPagePicture. a_relevant: first in the list (e.g. a puzzle's
        // own codex). Set again (same id): updated, redrawn if shown (a letter learned). Forgotten when
        // the book closes: set them on kBookOpened. False: no book open.
        virtual bool SetBookCodex(const char* a_id, const char* a_model, const char* a_image, float a_width, float a_height,
            const PageMark* a_marks, std::int32_t a_count, const char* a_font, std::uint32_t a_color, bool a_relevant) = 0;
        virtual bool RemoveBookCodex(const char* a_id) = 0;  // nullptr: all of them

        // --- version 5 ---------------------------------------------------------------------------
        // ShowPagePicture with letters in several fonts (e.g. a script's glyph and its Latin letter):
        // each mark names one of a_fonts (font names, e.g. "$MageScriptFont", "$HandwrittenFont") and
        // may have its own colour. MAIN THREAD ONLY.
        virtual bool ShowPagePicture2(std::int32_t a_side, const char* a_image, float a_width, float a_height, const PageMark2* a_marks,
            std::int32_t a_count, const char* const* a_fonts, std::int32_t a_fontCount, std::uint32_t a_color, bool a_backdrop) = 0;

        // --- version 6 ---------------------------------------------------------------------------
        // SetBookCodex with letters in several fonts (PageMark2, as ShowPagePicture2). MAIN/UI THREAD.
        virtual bool SetBookCodex2(const char* a_id, const char* a_model, const char* a_image, float a_width, float a_height,
            const PageMark2* a_marks, std::int32_t a_count, const char* const* a_fonts, std::int32_t a_fontCount, std::uint32_t a_color,
            bool a_relevant) = 0;

        // --- version 7 ---------------------------------------------------------------------------
        // ShowPagePicture2 and SetBookCodex2 with layers: images placed over the picture (a drawing
        // made of parts, e.g. a page of notes and a figure set into it). MAIN/UI THREAD.
        virtual bool ShowPagePicture3(std::int32_t a_side, const char* a_image, float a_width, float a_height, const PictureLayer* a_layers,
            std::int32_t a_layerCount, const PageMark2* a_marks, std::int32_t a_count, const char* const* a_fonts, std::int32_t a_fontCount,
            std::uint32_t a_color, bool a_backdrop) = 0;
        virtual bool SetBookCodex3(const char* a_id, const char* a_model, const char* a_image, float a_width, float a_height,
            const PictureLayer* a_layers, std::int32_t a_layerCount, const PageMark2* a_marks, std::int32_t a_count, const char* const* a_fonts,
            std::int32_t a_fontCount, std::uint32_t a_color, bool a_relevant) = 0;

        // --- version 8 ---------------------------------------------------------------------------
        // Book menu add-ons (IBookAddon above) and the services they draw with. MAIN/UI THREAD.
        virtual bool RegisterAddon(IBookAddon* a_addon) = 0;  // kept for the session
        [[nodiscard]] virtual bool         IsNoteOpen() const = 0;  // the open item is a note read on its own (one page)
        [[nodiscard]] virtual std::int32_t SlotForSide(std::int32_t a_side) const = 0;  // the page image (0-3) the open spread's side uses; -1: none
        [[nodiscard]] virtual std::uint32_t GetEditKey() const = 0;  // the key that starts writing (DXScanCode; the player's setting)
        virtual void RefreshSlots() = 0;  // the book asks for every slot's text again (SlotHtml)
        // a picture in a slot (as ShowPagePicture3, but by slot: a spare one an add-on draws)
        virtual bool ShowSlotPicture(std::int32_t a_slot, const char* a_image, float a_width, float a_height, const PictureLayer* a_layers,
            std::int32_t a_layerCount, const PageMark2* a_marks, std::int32_t a_count, const char* const* a_fonts, std::int32_t a_fontCount,
            std::uint32_t a_color, bool a_backdrop) = 0;
        virtual void HideSlotPicture(std::int32_t a_slot) = 0;  // -1: all
        // The framework's editor in a slot (its keys, formats, undo, copy/paste): caret and page length in
        // characters (SIZE_MAX: all). EndSlotEdit: what it holds (HTML, UTF-8), length needed; its caret.
        virtual bool        BeginSlotEdit(std::int32_t a_slot, std::size_t a_caret, std::size_t a_length) = 0;
        virtual std::size_t EndSlotEdit(char* a_html, std::size_t a_size, std::size_t* a_caret) = 0;
        virtual void        SetEditFocus(bool a_focus) = 0;
        // How many characters of a_html's text fit on one page of the open book; the HTML a page of it shows
        // (UTF-16, as SlotHtml returns), length needed.
        virtual std::size_t FitOnPage(const char* a_html) = 0;
        virtual std::size_t PageHtml(const char* a_html, char16_t* a_out, std::size_t a_size) = 0;
        // Notes pinned to books that a save from before Side Notes kept in the framework: (book, note) pairs,
        // FormIDs of this game; taken once (the framework forgets them). Returns how many pairs there are;
        // a_pairs nullptr: only counts them (nothing taken).
        virtual std::size_t TakeLegacyNotePins(std::uint32_t* a_pairs, std::size_t a_maxPairs) = 0;

        // --- version 9 ---------------------------------------------------------------------------
        // An add-on with its own interface on the book menu (e.g. Extended Book Menu: a movie loaded into
        // the menu's). While a_test says the cursor is over it, mouse presses there neither write nor turn
        // pages, and the menu's movie gets the mouse (also while writing). nullptr: none. ANY THREAD.
        virtual void SetOverlayHitTest(OverlayHitTest a_test, void* a_user) = 0;
        // true: keys and the menu's user events are kept from the book and the menu (the add-on reads the
        // keyboard with its own input sink, e.g. while one of its text fields has focus). Reset when the
        // book closes. ANY THREAD.
        virtual void SetKeyCapture(bool a_capture) = 0;
        // While writing (false otherwise), on the selection or, with none, on what is typed next:
        //   "font" a font name ("$HandwrittenFont", "$SkyrimBooks"...), "size" points, "color" RRGGBB,
        //   "align" left / center / right / justify (the paragraph),
        //   "bold" / "italic" / "underline" / "cross" / "black" (a_value ignored: toggles).
        // MAIN/UI THREAD.
        virtual bool ApplyFormat(const char* a_kind, const char* a_value) = 0;
        // While writing: book HTML put in at the caret (an <img src width height>, text...); "[pagebreak]"
        // starts a new page there. MAIN/UI THREAD.
        virtual bool InsertHtml(const char* a_html) = 0;
        virtual bool Undo() = 0;  // while writing; MAIN/UI THREAD
        virtual bool Redo() = 0;

        // --- version 10 --------------------------------------------------------------------------
        // What page of the open book is under a screen point (a_x, a_y: 0-1 from the top left; a_x < 0: the
        // mouse cursor), and where on it: for drawing on pages. False: no page there. MAIN/UI THREAD.
        virtual bool PickPage(float a_x, float a_y, PagePoint* a_out) = 0;
        // The page of the book (0 = the first) a page image (0-3) shows now, also the spare ones the page
        // turn shows; -1: none (empty, or an add-on's picture or note in it). MAIN/UI THREAD.
        [[nodiscard]] virtual std::int32_t PageForSlot(std::int32_t a_slot) const = 0;
        // true: the mouse wheel turns no pages (an add-on uses it, e.g. a drawing tool's brush size; read the
        // wheel with your own input sink). Reset when the book closes. ANY THREAD.
        virtual void SetWheelCapture(bool a_capture) = 0;

    protected:
        ~IFramework1() = default;
    };
}

#ifndef PIPER_APP_HELD_EDIT_H
#define PIPER_APP_HELD_EDIT_H

#include "piper/command_stack.h"

namespace piper::studio
{
    // Folds the edits a widget makes while it is held into one undo step.
    class HeldEdit
    {
    public:
        HeldEdit(CommandStack& stack) : stack_(stack) {}

        // Call right after the widget, before pushing its edit.
        void follow_last_item();
        // Call once a frame after every widget: a widget released, or no longer drawn, ends its step.
        void end_frame();

    private:
        void close();

        CommandStack& stack_;
        bool          open_{false};
        bool          held_{false};
    };
}

#endif

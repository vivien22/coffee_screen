/*
  GuardedUpload: a file received by the network and written in the flash as it comes, which gives way to the coffee (OPEN 5, decided by the owner:
  docs/ARCHITECTURE.md, section 7): it does not begin while the machine works, and it is dropped for good, not paused, when the machine starts in the
  middle: it can be sent again, and the start is immediate. The gate is looked at before every single write.

  Same rules for the firmware and for the phone app; what differs is where it goes (UploadTarget) and what it must be (UploadCheck, UploadChecks.h).
  Pure logic, tested on the PC (test/test_link_upload.cpp). The task of the web server only.

      start()  piece() piece() ...  end()  finish(): the answer to the request          cut(): the sender is gone, there is no answer
*/

#pragma once
#include <stddef.h>
#include <stdint.h>
#include "FlashGate.h"

// Where the file goes. Each function but drop() is one write or a few; a reason to refuse, or nullptr
class UploadTarget {
  public:
    virtual ~UploadTarget() {}
    virtual const char *open(size_t &room) = 0;                    // room: the most it can take
    virtual bool write(const uint8_t *data, size_t length) = 0;
    virtual const char *close(size_t length) = 0;                  // all is written: is it whole?
    virtual const char *keep() = 0;                                // the last write, which makes it the one in use
    virtual void drop() = 0;                                       // nothing of it will be used. MUST NOT write in the flash: the pump may run
};

// What the file must be: a reason to refuse it, or nullptr
class UploadCheck {
  public:
    virtual ~UploadCheck() {}
    virtual void reset() = 0;
    virtual const char *look(size_t offset, const uint8_t *data, size_t length) = 0;   // each piece in order, before it is written
    virtual const char *whole() = 0;                                                   // all seen
};

class GuardedUpload {
  public:
    enum Outcome { KEPT, WRONG, IN_USE };   // IN_USE: the machine works, or began to

    GuardedUpload(const FlashGate &gate, UploadTarget &target, UploadCheck &check) : gate_(gate), target_(target), check_(check) {}

    void start() {
      cut();   // (a second file in the same request)
      length_ = 0;
      check_.reset();
      if (!gate_.open()) {
        refuse(nullptr);
        return;
      }
      state_ = RECEIVING;
      const char *why = target_.open(room_);
      if (why != nullptr) {
        refuse(why);
      }
    }

    void piece(const uint8_t *data, size_t length) {
      if (state_ != RECEIVING || length == 0) {
        return;   // refused: the rest of the body is read and goes nowhere (and the core may end a file by an empty piece)
      }
      if (!gate_.open()) {
        refuse(nullptr);
        return;
      }
      const char *why = length > room_ - length_ ? "too big" : check_.look(length_, data, length);
      if (why == nullptr && !target_.write(data, length)) {
        why = "the flash could not be written";
      }
      if (why != nullptr) {
        refuse(why);
        return;
      }
      length_ += length;
    }

    void end() {
      if (state_ == RECEIVING) {
        state_ = WHOLE;
      }
    }

    void cut() {
      if (state_ == RECEIVING || state_ == WHOLE) {
        target_.drop();
      }
      state_ = NOTHING;
    }

    // Only a file whose end came in this request can be kept. why() tells the rest
    Outcome finish() {
      if (state_ == WHOLE) {
        const char *why = check_.whole();
        if (why != nullptr) {
          refuse(why);
        } else if (!gate_.open()) {
          refuse(nullptr);
        } else if ((why = target_.close(length_)) != nullptr) {
          refuse(why);
        } else if (!gate_.open()) {   // close() takes its time: it reads the file again
          refuse(nullptr);
        } else if ((why = target_.keep()) != nullptr) {
          refuse(why);
        } else {
          state_ = NOTHING;
          return KEPT;
        }
      }
      if (state_ != REFUSED) {
        cut();
        why_ = "no complete file in the request";
        return WRONG;
      }
      state_ = NOTHING;
      return why_ == nullptr ? IN_USE : WRONG;
    }

    const char *why() const { return why_ == nullptr ? "the machine is in use, send it again when it is at rest" : why_; }
    size_t length() const { return length_; }

  private:
    enum State { NOTHING, RECEIVING, WHOLE, REFUSED };

    // nullptr: the gate was closed. A failure with the gate closed is told as that too: a target that writes several times stops there
    void refuse(const char *why) {
      why_ = why != nullptr && gate_.open() ? why : nullptr;
      if (state_ == RECEIVING || state_ == WHOLE) {
        target_.drop();
      }
      state_ = REFUSED;
    }

    const FlashGate &gate_;
    UploadTarget &target_;
    UploadCheck &check_;
    State state_ = NOTHING;
    const char *why_ = nullptr;
    size_t room_ = 0;
    size_t length_ = 0;
};

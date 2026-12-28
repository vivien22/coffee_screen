/*
  ProfileKeeper: the profiles of a board that keeps them in files (the ESP32: storage/ProfileFilesXiao.h), as the application sees it. None on the
  Nano R4, whose profiles are compiled in (Profiles.h).

      begin()        in the setup, before the settings are read: the list of the profiles is filled (model/ShotProfile.h, profileUseList())
      changeWaits()  a profile checked and written by the network waits to take its place
      applyChange()  it does: ONE short step of the main loop, asked by the application when nothing uses the profiles

  Only the application calls it, in the main loop.
*/

#pragma once

class ProfileKeeper {
  public:
    virtual void begin() = 0;
    virtual bool changeWaits() const = 0;

    // Several block operations of the flash, some tens of ms each: at rest only. true: the list is another one, the settings have to be read again.
    // false: refused by the flash, or no longer wanted; the list is as it was
    virtual bool applyChange() = 0;

  protected:
    ~ProfileKeeper() {}
};

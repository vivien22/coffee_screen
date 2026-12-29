/*
  WebXiao: the web server of the machine, with the routes, the formats and the protection of the bridge (bridge/README.md), so that the journal page and the
  phone app find the same thing at both:

    /                 the journal page                    /state    the state as JSON            /log     the causes of the starts, the last events
    /status           the state, the console, the update  /console  the text of the console      /memory  the memory of the last 24 h
    /journal          the answer to j                     /curve?n= the whole curve of a coffee, its file (storage/CurveFile.h)
    POST /command     a console line, and its answer      POST /send  a console line, no answer  POST /tare
    POST /update      the firmware of this board          POST /app  the phone app               /app.apk  the phone app, for the phone

  What writes (/update, /app) wants the password, by HTTP Digest. What acts wants a POST with the header X-Coffee: 1, every route a name of the machine or its address (the headers ActionRequest.h and HostName.h of the bridge).

  A console line goes to the main loop as if it were typed on the USB port (LineMailbox): the same reader, the same refusals (an extraction that runs, the
  machine switched off). The server has nothing else of the machine than HandOver.h.

  One task, on the core 0, of the lowest priority: it also keeps the Wi-Fi. A silent sender can hold the server of the core for ever: a
  second task (the watch) then asks the control for a restart, which waits until nobody uses the machine.
*/

#pragma once

void webBegin();   // starts the two tasks, then the scale

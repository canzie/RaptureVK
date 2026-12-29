# Message Log

`MessageLog` (`Engine/include/rapture/messages/MessageLog.h`) holds what the user of the engine has to know about their own project, such as an error in a script or a graph that does not compile. The text log (`Log`) is for the engine itself. Every message is written to the text log too, so nothing is reported to both.

A message has a level, a text, a location and for a script error the call stack. The location is a name plus a place to go to, which is an asset, a line of a script or a node of a graph. It holds asset ids and not paths, so it survives a rename.

An error or warning that comes back within a second is counted on the message that is already there. Info only does that when it repeats the newest message, because it has to read in the order it happened.

## Who reports

- The first place that knows both what went wrong and where reports it.
- Whatever it calls only returns that it failed, as a `Result<T>` when the reason matters. A function that returns a `Result` never reports the failure itself.
- Whatever called it stays quiet, at most at trace level.
- A bug in the engine itself is an assert.

## Output panel

The Output panel shows the log, one line per message with its time, its text, how often it repeated and where it came from. It sits below the scripts in the scripting workspace and next to Properties in the world editor. Clicking where it came from, or Ctrl+clicking the line, opens what it is about, a script at the line of the error. A plain click selects the line, and the right click menu copies it. It stays at the newest message until it is scrolled up.

## Still open

- Most imports still write to the text log instead.
- Clicking a message about a graph node opens the material but does not select the node.
- The call stack of a script error is only in the text log.

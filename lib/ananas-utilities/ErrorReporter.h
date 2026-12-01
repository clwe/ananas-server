#ifndef ERRORREPORTER_H
#define ERRORREPORTER_H

#include <juce_core/juce_core.h>
#include <iostream>

namespace ananas
{
    /**
     * Prints an error once, rather than at every attempt, until it changes or
     * the attempt succeeds. For one thread.
     */
    class ErrorReporter
    {
    public:
        // Returns whether it was printed.
        bool report(const juce::String &error)
        {
            if (error == last) return false;
            last = error;
            std::cerr << error << std::endl;
            return true;
        }

        void clear() { last.clear(); }

    private:
        juce::String last;
    };
}

#endif //ERRORREPORTER_H

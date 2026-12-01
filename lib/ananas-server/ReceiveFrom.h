#ifndef RECEIVEFROM_H
#define RECEIVEFROM_H

#include <juce_core/juce_core.h>

namespace ananas::Server
{
    /**
     * Reads one datagram, without waiting for it.
     *
     * Instead of juce::DatagramSocket::read(), which gets the sender's address
     * from inet_ntoa(): that has one buffer for all threads, so a thread could
     * get the address of another thread's sender.
     *
     * @param senderIP Left as it is if nothing is read.
     * @return The number of bytes; 0 if there's no datagram (or an empty one);
     * -1 for an error (see errno).
     */
    int receiveFrom(int socketHandle, void *buffer, int bufferSize, juce::String &senderIP);
}

#endif //RECEIVEFROM_H

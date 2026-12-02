#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "csapp.h"

/*
Results from running port-for-user.pl:
- p:   59356 (for proxy)
- p+1: 59357 (for tiny)
*/

/* You won't lose style points for including this long line in your code */
static const char *user_agent_hdr = "User-Agent: Mozilla/5.0 (X11; Linux x86_64; rv:10.0.3) Gecko/20120305 Firefox/10.0.3\r\n";

#define PORT_LENGTH 16                  // port numbers are at most 5 digits, so this is plenty
#define EXTRA_HDRS_SIZE (4 * MAXBUF)    // room for the client's other headers (cookies can get big)
#define REQUEST_SIZE (EXTRA_HDRS_SIZE + 2 * MAXLINE)  // extra headers + request line, Host, and our own headers

/*
 * ERROR HANDLING RULE FOR THIS WHOLE FILE:
 * Every helper returns 0 on success and -1 on failure. We never call the
 * capitalized csapp wrappers (Rio_writen, Open_clientfd, ...) since they
 * exit() on error, and one bad client must not be able to kill the proxy.
 */

/* -------------------- Sending Functions -------------------- */

/*
 * Write exactly len bytes to a socket
 *
 * Parameters:
 *  - fd: socket to write to
 *  - buf: bytes to send
 *  - len: number of bytes to send
 *
 * Returns:
 *  - 0 if everything was written
 *  - -1 on a short write or error (ECONNRESET, EPIPE, ...), meaning "drop this client"
*/
int send_all(int fd, const char *buf, size_t len) {
    if (rio_writen(fd, (void *) buf, len) != (ssize_t) len)
        return -1;

    return 0;
}

/*
 * Send a short error response to the client
 * Used for 501 (unsupported method) and 502 (couldn't reach the end server)
 *
 * Parameters:
 *  - clientFd: socket connected to the client
 *  - status: status code and message, like "502 Bad Gateway"
*/
void clienterror(int clientFd, const char *status) {
    char msg[MAXLINE];

    snprintf(msg, sizeof(msg), "HTTP/1.0 %s\r\nConnection: close\r\n\r\n", status);
    send_all(clientFd, msg, strlen(msg));  // ignoring the result, we're dropping them next anyway
}

/* -------------------- Request Parsing -------------------- */

/*
 * Split a url like "http://host:8080/path" into its pieces
 *
 * Parameters:
 *  - uri: the url from the request line
 *  - host, port, path: buffers to fill in (port defaults to "80", path to "/")
 *
 * Returns:
 *  - 0 on success
 *  - -1 if the url isn't something we can handle
*/
int parse_uri(const char *uri, char *host, char *port, char *path) {
    // browsers always send the full "http://" url when talking to a proxy
    if (strncasecmp(uri, "http://", 7) != 0)
        return -1;
    const char *hostStart = uri + 7;

    // the path starts at the first '/' (or a '?' if the url is like "http://host?query")
    const char *pathStart = hostStart + strcspn(hostStart, "/?");
    const char *hostEnd = pathStart;  // one past the last char of "host[:port]"

    if (strlen(pathStart) + 1 >= MAXLINE) return -1;  // would overflow path

    if (*pathStart == '\0')
        strcpy(path, "/");                          // missing path, like "http://host"
    else if (*pathStart == '?')
        snprintf(path, MAXLINE, "/%s", pathStart);  // servers need the '/' in front of the query
    else
        strcpy(path, pathStart);                    // query strings stay part of the path

    // a ':' before the path means the url has an explicit port
    const char *colon = memchr(hostStart, ':', hostEnd - hostStart);

    if (colon == NULL) {
        strcpy(port, "80");
    }
    else {
        size_t portLen = hostEnd - colon - 1;
        if (portLen == 0 || portLen >= PORT_LENGTH) return -1;

        memcpy(port, colon + 1, portLen);
        port[portLen] = '\0';
        hostEnd = colon;  // the host is everything before the colon
    }

    // whatever is left in front is the hostname
    size_t hostLen = hostEnd - hostStart;
    if (hostLen == 0 || hostLen >= MAXLINE) return -1;

    memcpy(host, hostStart, hostLen);
    host[hostLen] = '\0';

    return 0;
}

/*
 * Read the first line of the request and break it into pieces
 * The line looks like "GET http://host[:port]/path HTTP/1.1"
 *
 * Parameters:
 *  - clientRio: rio buffer for the client
 *  - clientFd: socket connected to the client (for sending the 501)
 *  - host, port, path: buffers to fill in
 *
 * Returns:
 *  - 0 on success
 *  - -1 if the request line is bad, unsupported, or couldn't be read
*/
int read_request_line(rio_t *clientRio, int clientFd, char *host, char *port, char *path) {
    // each piece can be at most as long as the whole line, so MAXLINE can't overflow
    char line[MAXLINE], method[MAXLINE], uri[MAXLINE], version[MAXLINE];

    if (rio_readlineb(clientRio, line, MAXLINE) <= 0) return -1;
    if (sscanf(line, "%s %s %s", method, uri, version) != 3) return -1;

    // only GET is required, so anything else gets a 501
    if (strcasecmp(method, "GET") != 0) {
        fprintf(stderr, "Unsupported method: %s\n", method);
        clienterror(clientFd, "501 Not Implemented");
        return -1;
    }

    if (parse_uri(uri, host, port, path) < 0) {
        fprintf(stderr, "Bad url: %s\n", uri);
        return -1;
    }

    return 0;
}

/* -------------------- Forwarding Functions -------------------- */

/*
 * Read the client's headers and build the whole outgoing request in one buffer
 *
 * Headers we always set ourselves (User-Agent, Connection, Proxy-Connection)
 * are dropped from the client's copy so they don't show up twice. The client's
 * Host is kept if it sent one. Everything else is passed along unchanged.
 * Every line ends in \r\n and the request ends with a blank line.
 *
 * Parameters:
 *  - clientRio: rio buffer for the client, already past the request line
 *  - host, port, path: parsed pieces of the url
 *  - request: buffer (REQUEST_SIZE) that gets the finished request
 *
 * Returns:
 *  - 0 on success
 *  - -1 if reading failed, the client hung up early, or the headers were too big
*/
int build_request(rio_t *clientRio, const char *host, const char *port, const char *path, char *request) {
    char line[MAXLINE];
    char hostHdr[MAXLINE] = "";         // the client's Host line, if it sent one
    char extraHdrs[EXTRA_HDRS_SIZE];    // everything else, back to back
    size_t extraLen = 0;
    ssize_t n;

    extraHdrs[0] = '\0';

    // step 1: sort the client's headers until the blank line
    while (1) {
        n = rio_readlineb(clientRio, line, MAXLINE);
        if (n <= 0) return -1;                    // error, or client hung up early
        if (strcmp(line, "\r\n") == 0) break;     // blank line = end of headers

        if (strncasecmp(line, "Host:", 5) == 0) {
            strcpy(hostHdr, line);                // line is at most MAXLINE, so it fits
        }
        else if (strncasecmp(line, "User-Agent:", 11) == 0 ||
                 strncasecmp(line, "Connection:", 11) == 0 ||
                 strncasecmp(line, "Proxy-Connection:", 17) == 0) {
            continue;                             // we send our own versions
        }
        else {
            if (extraLen + n >= EXTRA_HDRS_SIZE) return -1;  // too many headers, drop the request
            strcpy(extraHdrs + extraLen, line);
            extraLen += n;
        }
    }

    // step 2: if the client didn't send a Host, build one from the url
    if (hostHdr[0] == '\0') {
        if (strcmp(port, "80") == 0)
            snprintf(hostHdr, sizeof(hostHdr), "Host: %s\r\n", host);
        else
            snprintf(hostHdr, sizeof(hostHdr), "Host: %s:%s\r\n", host, port);
    }

    // step 3: put it all together in order, always downgraded to HTTP/1.0
    snprintf(request, REQUEST_SIZE,
             "GET %s HTTP/1.0\r\n"
             "%s"                           // Host
             "%s"                           // User-Agent
             "Connection: close\r\n"
             "Proxy-Connection: close\r\n"
             "%s"                           // the client's other headers
             "\r\n",
             path, hostHdr, user_agent_hdr, extraHdrs);

    return 0;
}

/*
 * Copy the server's whole response to the client, byte for byte
 *
 * Uses a length-based read instead of readlineb because responses can be
 * binary (images) and may not have any newlines in them.
 *
 * Parameters:
 *  - serverFd: socket connected to the end server
 *  - clientFd: socket connected to the client
 *
 * Returns:
 *  - 0 once the server closes the connection (end of response)
 *  - -1 if reading or writing failed (like the client going away)
*/
int forward_response(int serverFd, int clientFd) {
    rio_t serverRio;
    char buf[MAXBUF];
    ssize_t n;

    rio_readinitb(&serverRio, serverFd);

    while ((n = rio_readnb(&serverRio, buf, sizeof(buf))) > 0) {
        if (send_all(clientFd, buf, n) < 0) return -1;
    }

    return (n < 0) ? -1 : 0;  // n == 0 is the normal end of a response
}

/* -------------------- Request Handling -------------------- */

/*
 * Handle one client's request from start to finish
 * (named doit to match the textbook's tiny.c)
 *
 * Any failure just returns early. The caller closes the client socket
 * either way, so there's nothing to clean up here except the server socket.
 *
 * Parameters:
 *  - clientFd: socket connected to the client
*/
void doit(int clientFd) {
    rio_t clientRio;
    char host[MAXLINE], port[PORT_LENGTH], path[MAXLINE];
    char request[REQUEST_SIZE];  // ~80KB on the stack, fine since we handle one client at a time

    rio_readinitb(&clientRio, clientFd);

    // part 1: read and parse the request line
    if (read_request_line(&clientRio, clientFd, host, port, path) < 0) return;

    // part 2: read the headers and build the request (before connecting, so bad requests cost nothing)
    if (build_request(&clientRio, host, port, path, request) < 0) return;

    // part 3: connect to the end server (lowercase version returns -1 instead of exiting)
    int serverFd = open_clientfd(host, port);
    if (serverFd < 0) {
        fprintf(stderr, "Could not connect to %s:%s\n", host, port);
        clienterror(clientFd, "502 Bad Gateway");  // tell the client why instead of leaving it hanging
        return;
    }

    // part 4: send the request, then relay the response (only if the request made it)
    if (send_all(serverFd, request, strlen(request)) == 0)
        forward_response(serverFd, clientFd);

    close(serverFd);
}

/* -------------------- Main -------------------- */

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <port>\n", argv[0]);
        return 1;
    }

    // writing to a closed socket normally sends SIGPIPE and kills the process
    // ignoring it makes the write fail with EPIPE instead, which send_all handles
    Signal(SIGPIPE, SIG_IGN);

    // failing to listen is the one fatal error, since there's nothing to serve
    int listenFd = open_listenfd(argv[1]);
    if (listenFd < 0) {
        fprintf(stderr, "Could not listen on port %s\n", argv[1]);
        return 1;
    }

    // scary -- run main loop! one client at a time
    while (1) {
        struct sockaddr_storage clientAddr;
        socklen_t clientLen = sizeof(clientAddr);

        // plain accept() instead of Accept(), which would exit on failure
        int clientFd = accept(listenFd, (SA *) &clientAddr, &clientLen);
        if (clientFd < 0) continue;  // e.g. client reset before we accepted, just wait for the next one

        doit(clientFd);
        close(clientFd);
    }
}

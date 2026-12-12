/*
 * Copyright (C) 2026 The pgexporter community
 *
 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice, this list
 * of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright notice, this
 * list of conditions and the following disclaimer in the documentation and/or other
 * materials provided with the distribution.
 *
 * 3. Neither the name of the copyright holder nor the names of its contributors may
 * be used to endorse or promote products derived from this software without specific
 * prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL
 * THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT
 * OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR
 * TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#ifndef PGEXPORTER_MESSAGE_H
#define PGEXPORTER_MESSAGE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <pgexporter.h>

#include <stdbool.h>
#include <stdlib.h>

#include <openssl/ssl.h>

#define MESSAGE_STATUS_ZERO  0
#define MESSAGE_STATUS_OK    1
#define MESSAGE_STATUS_ERROR 2

/** @struct message
 * Defines a message
 */
struct message
{
   signed char kind; /**< The kind of the message */
   ssize_t length;   /**< The length of the message */
   void* data;       /**< The message data */
} __attribute__((aligned(64)));

/**
 * Read a message in blocking mode
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @param msg The resulting message
 * @return One of MESSAGE_STATUS_ZERO, MESSAGE_STATUS_OK or MESSAGE_STATUS_ERROR
 */
int
pgexporter_read_block_message(SSL* ssl, int socket, struct message** msg);

/**
 * Read a complete typed message in blocking mode. The message must carry the
 * standard header (1 byte kind + 4 byte length); the read continues until the
 * number of bytes declared in the header has arrived, so a message split
 * across multiple network segments is never returned partially. A message
 * whose declared length is malformed (less than 4 bytes or larger than the
 * read buffer) is an error.
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @param msg The resulting message
 * @return One of MESSAGE_STATUS_ZERO, MESSAGE_STATUS_OK or MESSAGE_STATUS_ERROR
 */
int
pgexporter_read_complete_message(SSL* ssl, int socket, struct message** msg);

/**
 * Read a complete message with a timeout, see pgexporter_read_complete_message()
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @param timeout The timeout in seconds, 0 waits forever
 * @param msg The resulting message
 * @return One of MESSAGE_STATUS_ZERO, MESSAGE_STATUS_OK or MESSAGE_STATUS_ERROR
 */
int
pgexporter_read_complete_timeout_message(SSL* ssl, int socket, int timeout, struct message** msg);

/**
 * Read a message with a timeout
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @param timeout The timeout in seconds
 * @param msg The resulting message
 * @return One of MESSAGE_STATUS_ZERO, MESSAGE_STATUS_OK or MESSAGE_STATUS_ERROR
 */
int
pgexporter_read_timeout_message(SSL* ssl, int socket, int timeout, struct message** msg);

/**
 * Write a message using a socket
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @param msg The message
 * @return One of MESSAGE_STATUS_ZERO, MESSAGE_STATUS_OK or MESSAGE_STATUS_ERROR
 */
int
pgexporter_write_message(SSL* ssl, int socket, struct message* msg);

/**
 * Clear the current message
 */
void
pgexporter_clear_message(void);

/**
 * Copy a message
 * @param msg The resulting message
 * @return The copy
 */
struct message*
pgexporter_copy_message(struct message* msg);

/**
 * Free a message
 * @param msg The resulting message
 */
void
pgexporter_free_message(struct message* msg);

/**
 * Get the message buffer from a watcher
 * @param watcher The I/O watcher
 * @return The message buffer
 */
struct message*
pgexporter_get_watcher_message(struct io_watcher* watcher);

/**
 * Receive a message using a watcher (event loop path)
 * 
 * NOTE: Currently UNUSED in pgexporter. Kept for potential future use
 * if asynchronous PostgreSQL query execution is implemented.
 * 
 * @param watcher The I/O watcher
 * @param msg The resulting message
 * @return One of MESSAGE_STATUS_ZERO, MESSAGE_STATUS_OK or MESSAGE_STATUS_ERROR
 */
int
pgexporter_recv_message(struct io_watcher* watcher, struct message** msg);

/**
 * Send a message using a watcher (event loop path)
 * 
 * NOTE: Currently UNUSED in pgexporter. Kept for potential future use
 * if asynchronous PostgreSQL query execution is implemented.
 * 
 * @param watcher The I/O watcher
 * @param msg The message
 * @return One of MESSAGE_STATUS_ZERO, MESSAGE_STATUS_OK or MESSAGE_STATUS_ERROR
 */
int
pgexporter_send_message(struct io_watcher* watcher, struct message* msg);

/**
 * Is the connection valid
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @return true upon success, otherwise false
 */
bool
pgexporter_connection_isvalid(SSL* ssl, int socket);

/**
 * Log a message
 * @param msg The message
 */
void
pgexporter_log_message(struct message* msg);

/**
 * Write a notice message
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_write_notice(SSL* ssl, int socket);

/**
 * Write a terminate message
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_write_terminate(SSL* ssl, int socket);

/**
 * Write an empty message
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_write_empty(SSL* ssl, int socket);

/**
 * Write a connection refused message
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_write_connection_refused(SSL* ssl, int socket);

/**
 * Write a connection refused message (protocol 1 or 2)
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_write_connection_refused_old(SSL* ssl, int socket);

/**
 * Write TLS response
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_write_tls(SSL* ssl, int socket);

/**
 * Create an auth password response message
 * @param password The password
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_auth_password_response(char* password, struct message** msg);

/**
 * Write an auth SCRAM-SHA-256 message
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_write_auth_scram256(SSL* ssl, int socket);

/**
 * Create an auth SCRAM-SHA-256 response message
 * @param nounce The nounce
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_auth_scram256_response(char* nounce, struct message** msg);

/**
 * Create an auth SCRAM-SHA-256/Continue message
 * @param cn The client nounce
 * @param sn The server nounce
 * @param salt The salt
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_auth_scram256_continue(char* cn, char* sn, char* salt, struct message** msg);

/**
 * Create an auth SCRAM-SHA-256/Continue response message
 * @param wp The without proff
 * @param p The proff
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_auth_scram256_continue_response(char* wp, char* p, struct message** msg);

/**
 * Create an auth SCRAM-SHA-256/Final message
 * @param ss The server signature (BASE64)
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_auth_scram256_final(char* ss, struct message** msg);

/**
 * Write an auth success message
 * @param ssl The SSL struct
 * @param socket The socket descriptor
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_write_auth_success(SSL* ssl, int socket);

/**
 * Create a SSL message
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_ssl_message(struct message** msg);

/**
 * Create a startup message
 * @param username The user name
 * @param database The database
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_startup_message(char* username, char* database, struct message** msg);

/**
 * Create a Query message for the simple query protocol
 * @param sql The SQL text
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_query_message(char* sql, struct message** msg);

/**
 * Create a Parse message for the extended query protocol.
 * All parameter types are left unspecified so the server infers them.
 * @param stmt The prepared statement name, or "" for the unnamed statement
 * @param sql The SQL text, using $1..$n placeholders
 * @param nparams The number of parameters, 0 to 65535
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_parse_message(char* stmt, char* sql, int nparams, struct message** msg);

/**
 * Create a Bind message for the extended query protocol.
 * Parameters are sent and results requested in text format.
 * @param portal The portal name, or "" for the unnamed portal
 * @param stmt The prepared statement name, or "" for the unnamed statement
 * @param nparams The number of parameters, 0 to 65535
 * @param values The parameter values; a NULL entry is sent as SQL NULL
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_bind_message(char* portal, char* stmt, int nparams, char** values, struct message** msg);

/**
 * Create a Describe message for the extended query protocol
 * @param type 'S' for a prepared statement, 'P' for a portal
 * @param name The statement or portal name, or "" for the unnamed one
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_describe_message(char type, char* name, struct message** msg);

/**
 * Create an Execute message for the extended query protocol
 * @param portal The portal name, or "" for the unnamed portal
 * @param max_rows The maximum number of rows to return, 0 for no limit
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_execute_message(char* portal, int max_rows, struct message** msg);

/**
 * Create a Sync message for the extended query protocol
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_sync_message(struct message** msg);

/**
 * Create a Close message for the extended query protocol
 * @param type 'S' for a prepared statement, 'P' for a portal
 * @param name The statement or portal name, or "" for the unnamed one
 * @param msg The resulting message
 * @return 0 upon success, otherwise 1
 */
int
pgexporter_create_close_message(char type, char* name, struct message** msg);

#ifdef __cplusplus
}
#endif

#endif

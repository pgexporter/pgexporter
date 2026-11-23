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

#ifndef PGEXPORTER_PROMETHEUS_H
#define PGEXPORTER_PROMETHEUS_H

#include <openssl/crypto.h>
#ifdef __cplusplus
extern "C" {
#endif

#include <art.h>
#include <ev.h>
#include <stdlib.h>

struct query_alts_base;

/**
 * ART-based metrics container for each category
 */
typedef struct prometheus_metrics_container
{
   struct art* general_metrics;        /**< The general metrics */
   struct art* server_metrics;         /**< The server metrics */
   struct art* version_metrics;        /**< The PostgreSQL version metrics */
   struct art* uptime_metrics;         /**< The PostgreSQL uptime metrics */
   struct art* primary_metrics;        /**< The primary metrics */
   struct art* fips_metrics;           /**< The FIPS metrics */
   struct art* core_metrics;           /**< The pgexporter core metrics */
   struct art* extension_metrics;      /**< The extension metrics */
   struct art* extension_list_metrics; /**< The extension list metrics */
   struct art* settings_metrics;       /**< The PostgreSQL settings metrics */
   struct art* custom_metrics;         /**< The custom metrics */
   struct art* alert_metrics;          /**< The alert metrics */
} prometheus_metrics_container_t;

/**
 * Scrape metrics directly from PostgreSQL and populate the container.
 *
 * On success the caller owns *container and must release it with pgexporter_prometheus_destroy_container().
 * On failure no container is returned and the connections are closed first.
 *
 * @param container The pointer to store the allocated and populated container
 * @return 0 on success, 1 on failure
 */
int
pgexporter_prometheus_scrape(prometheus_metrics_container_t** container);

/**
 * Scrape like pgexporter_prometheus_scrape(), but while holding the metrics cache lock.
 *
 * The server connections are kept in shared memory, so a process that scrapes outside
 * of the /metrics endpoint must use this to not run at the same time as a /metrics scrape.
 *
 * @param container The pointer to store the allocated and populated container
 * @return 0 on success, 1 on failure or if the lock wasn't acquired within blocking_timeout
 */
int
pgexporter_prometheus_scrape_exclusive(prometheus_metrics_container_t** container);

/**
 * Destroy a metrics container
 *
 * @param container The container to destroy
 */
void
pgexporter_prometheus_destroy_container(prometheus_metrics_container_t* container);

/**
 * Helper to get the formatted string value from a metric iterator.
 *
 * The returned string is borrowed from the metric value inside the container
 * and must NOT be freed by the caller; it is valid until the container is
 * destroyed.
 *
 * @param iter The ART iterator
 * @param value Output parameter for the string value
 * @return 1 if successfully retrieved, 0 otherwise
 */
int
pgexporter_prometheus_iterator_value(struct art_iterator* iter, char** value);

/*
 * Value to disable the Prometheus cache,
 * it is equivalent to set `metrics_cache`
 * to 0 (seconds).
 */
#define PGEXPORTER_PROMETHEUS_CACHE_DISABLED 0

/**
 * Max size of the cache (in bytes).
 * If the cache request exceeds this size
 * the caching should be aborted in some way.
 */
#define PROMETHEUS_MAX_CACHE_SIZE (1024 * 1024)

/**
 * The default cache size in the case
 * the user did not set any particular
 * configuration option.
 */
#define PROMETHEUS_DEFAULT_CACHE_SIZE (256 * 1024)

/**
 * Create a prometheus instance
 * @param client_ssl The client SSL structure
 * @param fd The client descriptor
 */
void
pgexporter_prometheus(SSL* client_ssl, int fd);

/**
 * Reset the counters and histograms
 */
void
pgexporter_prometheus_reset(void);

/**
 * Add a logging count
 * @param logging The logging type
 */
void
pgexporter_prometheus_logging(int logging);

/**
 * Allocates, for the first time, the Prometheus cache.
 *
 * The cache structure, as well as its dynamically sized payload,
 * are created as shared memory chunks.
 *
 * Assumes the shared memory for the configuration is already set.
 *
 * The cache will be allocated as soon as this method is invoked,
 * even if the cache has not been configured at all!
 *
 * If the memory cannot be allocated, the function issues errors
 * in the logs and disables the caching machinaery.
 *
 * @param p_size a pointer to where to store the size of
 * allocated chunk of memory
 * @param p_shmem the pointer to the pointer at which the allocated chunk
 * of shared memory is going to be inserted
 *
 * @return 0 on success
 */
int
pgexporter_init_prometheus_cache(size_t* p_size, void** p_shmem);

/**
 * Build a column-name array for pgexporter_custom_query() from a query alternative.
 *
 * Returns NULL when the node is NULL, is a histogram, or defines no columns,
 * or if memory allocation fails. The caller owns the returned array (not the
 * individual strings) and must free() it.
 *
 * @param node The query alternative base node
 * @return Newly allocated array of column name pointers, or NULL
 */
char**
pgexporter_alloc_column_names(struct query_alts_base* node);

#ifdef __cplusplus
}
#endif

#endif

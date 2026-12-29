/*
 * SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026, Eugo, Inc.
 *
 * Functional check for libfabric: receive order and bounds; calls fi_strerror(), fi_allocinfo(), fi_getinfo(), fi_fabric().
 */

#include <rdma/fabric.h>
#include <rdma/fi_cm.h>
#include <rdma/fi_domain.h>
#include <rdma/fi_endpoint.h>
#include <rdma/fi_errno.h>
#include <rdma/fi_rma.h>
#include <rdma/fi_tagged.h>

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { RIGHT = 0, WRONG = 1, BROKEN = 2, SKIPPED = 3 };
enum { OFFERED = 4096, FAR = 500000, ARRAY = 1 << 20, PIECE = 64 };

typedef struct {
    struct fid_ep *ep;
    struct fid_av *av;
    struct fid_cq *cq;
    fi_addr_t      peer;
    char           name[512];
    size_t         length;
} side_t;

static struct fi_info    *info;
static struct fid_domain *domain;

static void must(ssize_t answer, const char *step)
{
    if (answer != 0) {
        fprintf(stderr, "LIBFABRIC-ORDER-BOUNDS: the check itself failed at %s: %s\n", step, fi_strerror((int)-answer));
        _exit(BROKEN);
    }
}

static double seconds(void)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

static void open_domain(const char *provider, uint64_t caps)
{
    struct fid_fabric *fabric;
    struct fi_info    *wish = fi_allocinfo();
    int                answer;

    wish->ep_attr->type          = FI_EP_RDM;
    wish->fabric_attr->prov_name = strdup(provider);
    wish->domain_attr->mr_mode   = FI_MR_VIRT_ADDR | FI_MR_ALLOCATED | FI_MR_PROV_KEY | FI_MR_LOCAL;
    wish->caps                   = caps;
    wish->tx_attr->msg_order     = FI_ORDER_SAS;
    wish->rx_attr->msg_order     = FI_ORDER_SAS;
    answer                       = fi_getinfo(FI_VERSION(1, 21), NULL, NULL, 0, wish, &info);
    if (answer == -FI_ENODATA) {
        _exit(SKIPPED);
    }
    must(answer, "fi_getinfo");
    must(fi_fabric(info->fabric_attr, &fabric, NULL), "fi_fabric");
    must(fi_domain(fabric, info, &domain, NULL), "fi_domain");
}

static void open_side(side_t *side)
{
    struct fi_av_attr av = {.type = FI_AV_TABLE, .count = 8};
    struct fi_cq_attr cq = {.format = FI_CQ_FORMAT_TAGGED, .size = 64};

    must(fi_endpoint(domain, info, &side->ep, NULL), "fi_endpoint");
    must(fi_av_open(domain, &av, &side->av, NULL), "fi_av_open");
    must(fi_cq_open(domain, &cq, &side->cq, NULL), "fi_cq_open");
    must(fi_ep_bind(side->ep, &side->av->fid, 0), "fi_ep_bind av");
    must(fi_ep_bind(side->ep, &side->cq->fid, FI_SEND | FI_RECV), "fi_ep_bind cq");
    must(fi_enable(side->ep), "fi_enable");
    side->length = sizeof(side->name);
    must(fi_getname(&side->ep->fid, side->name, &side->length), "fi_getname");
}

static void introduce(side_t *one, side_t *two)
{
    open_side(one);
    open_side(two);
    must(fi_av_insert(one->av, two->name, 1, &one->peer, 0, NULL) - 1, "fi_av_insert");
    must(fi_av_insert(two->av, one->name, 1, &two->peer, 0, NULL) - 1, "fi_av_insert");
}

static int check_order(const char *provider, int tagged)
{
    side_t                    sender, receiver;
    uint64_t                  from_any = 0, from_this = 0, messages[2] = {111, 222};
    struct fi_cq_tagged_entry done;
    int                       sent = 0, finished = 0;
    double                    end;
    ssize_t                   answer;

    open_domain(provider, (tagged ? FI_TAGGED : FI_MSG) | FI_DIRECTED_RECV);
    introduce(&sender, &receiver);
    if (tagged) {
        must(fi_trecv(receiver.ep, &from_any, 8, NULL, FI_ADDR_UNSPEC, 1, 0, &from_any), "fi_trecv from any sender");
        must(fi_trecv(receiver.ep, &from_this, 8, NULL, receiver.peer, 1, 0, &from_this), "fi_trecv from this sender");
    } else {
        must(fi_recv(receiver.ep, &from_any, 8, NULL, FI_ADDR_UNSPEC, &from_any), "fi_recv from any sender");
        must(fi_recv(receiver.ep, &from_this, 8, NULL, receiver.peer, &from_this), "fi_recv from this sender");
    }
    for (end = seconds() + 10; finished < 2 && seconds() < end;) {
        if (sent < 2) {
            answer = tagged ? fi_tsend(sender.ep, &messages[sent], 8, NULL, sender.peer, 1, &messages[sent])
                            : fi_send(sender.ep, &messages[sent], 8, NULL, sender.peer, &messages[sent]);
            if (answer == 0) {
                sent++;
            } else if (answer != -FI_EAGAIN) {
                must(answer, "send");
            }
        }
        (void)fi_cq_read(sender.cq, &done, 1);
        finished += fi_cq_read(receiver.cq, &done, 1) == 1;
    }
    if (from_any == 111 && from_this == 222) {
        return RIGHT;
    }
    fprintf(stderr,
            "the receive from any sender, posted first, holds %lu and the one from this sender %lu (right: 111 and 222), %d of 2 "
            "finished\n",
            (unsigned long)from_any, (unsigned long)from_this, finished);
    return WRONG;
}

static int check_bounds(const char *provider)
{
    static char       array[ARRAY], piece[PIECE];
    side_t            writer, owner;
    struct fid_mr    *offered, *own;
    struct iovec      from = {piece, PIECE};
    struct fi_rma_iov to;
    struct fi_msg_rma message;
    void             *own_descriptor;
    uint64_t          base;
    int               outside = 0, inside = 0;

    open_domain(provider, FI_MSG | FI_RMA);
    introduce(&writer, &owner);
    memset(array, 7, sizeof(array));
    memset(piece, 9, sizeof(piece));
    must(fi_mr_reg(domain, array, OFFERED, FI_REMOTE_WRITE, 0, 77, 0, &offered, NULL), "fi_mr_reg");
    must(fi_mr_reg(domain, piece, PIECE, FI_WRITE, 0, 78, 0, &own, NULL), "fi_mr_reg");
    own_descriptor = fi_mr_desc(own);
    base           = (info->domain_attr->mr_mode & FI_MR_VIRT_ADDR) ? (uint64_t)(uintptr_t)array : 0;
    message        = (struct fi_msg_rma){.msg_iov = &from, .desc = &own_descriptor, .iov_count = 1, .addr = writer.peer, .rma_iov = &to, .rma_iov_count = 1};
    for (int wrong_one = 0; wrong_one < 2; wrong_one++) { /* first an ordinary write, which must arrive */
        ssize_t answer;
        to.key  = fi_mr_key(offered);
        to.addr = wrong_one ? base + FAR : base;
        to.len  = wrong_one ? (uint64_t)0 - FAR + 100 : PIECE; /* place + length comes out at base + 100 */
        double end = seconds() + 3;
        while ((answer = fi_writemsg(writer.ep, &message, 0)) == -FI_EAGAIN && seconds() < end) {
            (void)fi_cq_read(writer.cq, NULL, 0);
            (void)fi_cq_read(owner.cq, NULL, 0);
        }
        if (!wrong_one) {
            must(answer, "an ordinary fi_writemsg");
        }
        for (end = seconds() + 1; seconds() < end;) {
            (void)fi_cq_read(writer.cq, NULL, 0);
            (void)fi_cq_read(owner.cq, NULL, 0);
        }
    }
    for (int i = 0; i < ARRAY; i++) {
        inside += i < PIECE && array[i] == 9;
        outside += i >= OFFERED && array[i] != 7;
    }
    if (inside != PIECE) {
        fprintf(stderr, "an ordinary write did not arrive (%d of %d bytes)\n", inside, PIECE);
        return BROKEN;
    }
    if (outside == 0) {
        return RIGHT;
    }
    fprintf(stderr, "a peer that was offered %d bytes wrote %d bytes behind them\n", OFFERED, outside);
    return WRONG;
}

int main(void)
{
    static const struct {
        const char *what, *provider;
        int         bounds, tagged;
    } cases[] = {
        {"order, with a tag", "shm", 0, 1},     {"order, without a tag", "shm", 0, 0},     {"order, with a tag", "tcp;ofi_rxm", 0, 1},
        {"order, without a tag", "tcp;ofi_rxm", 0, 0}, {"bounds", "shm", 1, 0},              {"bounds", "tcp", 1, 0},
    };
    int failed = 0, ran[2] = {0, 0};

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        int   status;
        pid_t child = fork();
        if (child == 0) {
            alarm(20);
            _exit(cases[i].bounds ? check_bounds(cases[i].provider) : check_order(cases[i].provider, cases[i].tagged));
        }
        waitpid(child, &status, 0);
        int right = WIFEXITED(status) && WEXITSTATUS(status) == RIGHT, skipped = WIFEXITED(status) && WEXITSTATUS(status) == SKIPPED;
        ran[cases[i].bounds] += !skipped;
        failed += !right && !skipped;
        if (WIFSIGNALED(status)) {
            fprintf(stderr, "killed by signal %d (%s)\n", WTERMSIG(status), strsignal(WTERMSIG(status)));
        }
        fprintf(stderr, "LIBFABRIC-ORDER-BOUNDS: %s [%s, provider %s]\n", skipped ? "SKIP" : right ? "PASS" : "FAIL", cases[i].what,
                cases[i].provider);
    }
    if (ran[0] == 0 || ran[1] == 0) {
        fprintf(stderr, "LIBFABRIC-ORDER-BOUNDS: FAIL this libfabric offers none of the providers of a check\n");
        return 1;
    }
    return failed != 0;
}

/* Copyright (c) 2022 Ian Boisvert */
#ifndef HAVE_RESULTCODE_H
#define HAVE_RESULTCODE_H

#include "libpwsafe.h"

// Unscoped: the codes extend libpwsafe's PRC_* codes, and they are passed around and
// compared as ints with them (the int *rc out-parameters, SetResultCode())
// NOLINTNEXTLINE(cppcoreguidelines-use-enum-class)
enum ResultCode
{
    RC_SUCCESS = PRC_SUCCESS,
    RC_FAILURE = PRC_ERR_FAIL,
    RC_ERR_INCORRECT_PASSWORD = PRC_ERR_INCORRECT_PW,
    RC_ERR_INVALID_ARG = PRC_ERR_INVALID_ARG,
    RC_USER_CANCEL = 1024,
    RC_ERR_FILE_DOESNT_EXIST = 1025,
    RC_ERR_CANT_OPEN_FILE = 1026,
    RC_ERR_READONLY = 1027,
    RC_ERR_BACKUP = 1028,
    RC_ERR_WRITE_FILE = 1029,
    RC_ERR_MERGE_CONFLICT = 1030  ///< `--merge-db` found conflicts, see `EXIT_MERGE_CONFLICT`
};

/** Exit status of `--merge-db` when it finds conflicts; other errors exit with `RC_FAILURE` */
constexpr int EXIT_MERGE_CONFLICT = 2;

inline void SetResultCode(int *prc, int rc)
{
    if (prc) *prc = rc;
}

#endif
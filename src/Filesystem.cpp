/* Copyright 2023 Ian Boisvert */
#include "Filesystem.h"
#include "NoDestructor.h"

Filesystem &Filesystem::Instance()
{
    static NoDestructor<Filesystem> instance;
    return *instance;
}

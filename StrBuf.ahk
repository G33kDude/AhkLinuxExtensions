StrBuf(str, encoding) {
    buf := Buffer(StrPut(str, encoding))
    StrPut(str, buf, encoding)
    return buf
}
static int g_value = 21;
static int* g_value_ptr = &g_value;

__declspec(noinline) static int read_value(void) {
    return *g_value_ptr;
}

int main(void) {
    return read_value() * 2;
}

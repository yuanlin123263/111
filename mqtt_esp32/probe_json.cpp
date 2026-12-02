#include <ArduinoJson.h>
#include <cstdio>

int main()
{
    StaticJsonDocument<192> doc;
    deserializeJson(doc, R"({"relay":"1"})");

    printf("as<int>()         = %d\n", doc["relay"].as<int>());
    printf("is<const char*>() = %d\n", (int)doc["relay"].is<const char*>());
    printf("is<int>()         = %d\n", (int)doc["relay"].is<int>());
    printf("| 0               = %d\n", doc["relay"] | 0);
    return 0;
}

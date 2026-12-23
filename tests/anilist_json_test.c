#include "anilist_json.h"
#include <assert.h>
#include <string.h>
int main(void) {
 const char *json="{\"data\":{\"Page\":{\"media\":[{\"id\":101,\"title\":{\"romaji\":\"A \\u0026 B\",\"english\":\"A & B\"},\"coverImage\":{\"large\":\"https://img.test/a.jpg\"},\"episodes\":12,\"averageScore\":87},{\"id\":102,\"title\":{\"romaji\":\"Second\",\"english\":null},\"coverImage\":{\"large\":null},\"episodes\":null,\"averageScore\":null}]}}}";
 AnilistMedia out[6]; size_t count=0;
 assert(anilist_parse_trending(json,strlen(json),out,6,&count)==0);
 assert(count==2 && out[0].id==101 && out[0].episodes==12 && out[0].average_score==87);
 assert(strcmp(out[0].romaji,"A & B")==0 && strcmp(out[0].cover_url,"https://img.test/a.jpg")==0);
 assert(out[1].id==102 && out[1].episodes==0 && out[1].english[0]=='\\0');
 assert(anilist_parse_trending("{broken",7,out,6,&count)<0);
 return 0;
}

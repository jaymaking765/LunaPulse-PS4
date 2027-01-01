package com.lunapulse.app.data

import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL

data class Anime(
    val id: Int,
    val title: String,
    val coverImage: String?,
    val episodes: Int?,
    val score: Int?,
    val genres: List<String>,
    val description: String?
)

object AniListRepository {
    private const val ENDPOINT = "https://graphql.anilist.co"

    suspend fun trending(): List<Anime> = request(
        """
        query {
          Page(perPage: 12) {
            media(type: ANIME, sort: TRENDING_DESC, isAdult: false) {
              id
              title { romaji english }
              coverImage { large }
              episodes
              averageScore
              genres
              description(asHtml: false)
            }
          }
        }
        """.trimIndent()
    )

    suspend fun search(query: String): List<Anime> = request(
        """
        query (${'
          Page(perPage: 20) {
            media(type: ANIME, search: ${'
              id
              title { romaji english }
              coverImage { large }
              episodes
              averageScore
              genres
              description(asHtml: false)
            }
          }
        }
        """.trimIndent(),
        query
    )

    private suspend fun request(graphql: String, search: String? = null): List<Anime> {
        val connection = (URL(ENDPOINT).openConnection() as HttpURLConnection).apply {
            requestMethod = "POST"
            connectTimeout = 10_000
            readTimeout = 15_000
            doOutput = true
            setRequestProperty("Content-Type", "application/json")
            setRequestProperty("Accept", "application/json")
        }
        try {
            val body = JSONObject().put("query", graphql)
            if (search != null) body.put("variables", JSONObject().put("search", search))
            connection.outputStream.use { it.write(body.toString().toByteArray(Charsets.UTF_8)) }
            val code = connection.responseCode
            val stream = if (code in 200..299) connection.inputStream else connection.errorStream
            val response = stream.bufferedReader(Charsets.UTF_8).use { it.readText() }
            if (code !in 200..299) throw IllegalStateException("AniList returned HTTP $code")
            val root = JSONObject(response)
            if (root.has("errors")) throw IllegalStateException("AniList could not complete the request")
            val media = root.getJSONObject("data").getJSONObject("Page").getJSONArray("media")
            return buildList {
                for (index in 0 until media.length()) {
                    val item = media.getJSONObject(index)
                    val titleObject = item.optJSONObject("title")
                    val title = titleObject?.optString("english").orEmpty()
                        .ifBlank { titleObject?.optString("romaji").orEmpty() }
                    if (title.isBlank()) continue
                    val cover = item.optJSONObject("coverImage")?.optString("large")
                    val genresJson = item.optJSONArray("genres")
                    val genres = buildList {
                        if (genresJson != null) {
                            for (genreIndex in 0 until genresJson.length()) add(genresJson.optString(genreIndex))
                        }
                    }
                    add(
                        Anime(
                            id = item.optInt("id"),
                            title = title,
                            coverImage = cover?.takeIf { it.startsWith("https://") },
                            episodes = if (item.isNull("episodes")) null else item.optInt("episodes"),
                            score = if (item.isNull("averageScore")) null else item.optInt("averageScore"),
                            genres = genres,
                            description = item.optString("description").takeIf { it.isNotBlank() }
                        )
                    )
                }
            }
        } finally {
            connection.disconnect()
        }
    }
}
}{'
          Page(perPage: 20) {
            media(type: ANIME, search: $search, sort: SEARCH_MATCH, isAdult: false) {
              id
              title { romaji english }
              coverImage { large }
              episodes
              averageScore
              genres
              description(asHtml: false)
            }
          }
        }
        """.trimIndent(),
        query
    )

    private suspend fun request(graphql: String, search: String? = null): List<Anime> {
        val connection = (URL(ENDPOINT).openConnection() as HttpURLConnection).apply {
            requestMethod = "POST"
            connectTimeout = 10_000
            readTimeout = 15_000
            doOutput = true
            setRequestProperty("Content-Type", "application/json")
            setRequestProperty("Accept", "application/json")
        }
        try {
            val body = JSONObject().put("query", graphql)
            if (search != null) body.put("variables", JSONObject().put("search", search))
            connection.outputStream.use { it.write(body.toString().toByteArray(Charsets.UTF_8)) }
            val code = connection.responseCode
            val stream = if (code in 200..299) connection.inputStream else connection.errorStream
            val response = stream.bufferedReader(Charsets.UTF_8).use { it.readText() }
            if (code !in 200..299) throw IllegalStateException("AniList returned HTTP $code")
            val root = JSONObject(response)
            if (root.has("errors")) throw IllegalStateException("AniList could not complete the request")
            val media = root.getJSONObject("data").getJSONObject("Page").getJSONArray("media")
            return buildList {
                for (index in 0 until media.length()) {
                    val item = media.getJSONObject(index)
                    val titleObject = item.optJSONObject("title")
                    val title = titleObject?.optString("english").orEmpty()
                        .ifBlank { titleObject?.optString("romaji").orEmpty() }
                    if (title.isBlank()) continue
                    val cover = item.optJSONObject("coverImage")?.optString("large")
                    val genresJson = item.optJSONArray("genres")
                    val genres = buildList {
                        if (genresJson != null) {
                            for (genreIndex in 0 until genresJson.length()) add(genresJson.optString(genreIndex))
                        }
                    }
                    add(
                        Anime(
                            id = item.optInt("id"),
                            title = title,
                            coverImage = cover?.takeIf { it.startsWith("https://") },
                            episodes = if (item.isNull("episodes")) null else item.optInt("episodes"),
                            score = if (item.isNull("averageScore")) null else item.optInt("averageScore"),
                            genres = genres,
                            description = item.optString("description").takeIf { it.isNotBlank() }
                        )
                    )
                }
            }
        } finally {
            connection.disconnect()
        }
    }
}
}search: String) {
          Page(perPage: 20) {
            media(type: ANIME, search: $search, sort: SEARCH_MATCH, isAdult: false) {
              id
              title { romaji english }
              coverImage { large }
              episodes
              averageScore
              genres
              description(asHtml: false)
            }
          }
        }
        """.trimIndent(),
        query
    )

    private suspend fun request(graphql: String, search: String? = null): List<Anime> {
        val connection = (URL(ENDPOINT).openConnection() as HttpURLConnection).apply {
            requestMethod = "POST"
            connectTimeout = 10_000
            readTimeout = 15_000
            doOutput = true
            setRequestProperty("Content-Type", "application/json")
            setRequestProperty("Accept", "application/json")
        }
        try {
            val body = JSONObject().put("query", graphql)
            if (search != null) body.put("variables", JSONObject().put("search", search))
            connection.outputStream.use { it.write(body.toString().toByteArray(Charsets.UTF_8)) }
            val code = connection.responseCode
            val stream = if (code in 200..299) connection.inputStream else connection.errorStream
            val response = stream.bufferedReader(Charsets.UTF_8).use { it.readText() }
            if (code !in 200..299) throw IllegalStateException("AniList returned HTTP $code")
            val root = JSONObject(response)
            if (root.has("errors")) throw IllegalStateException("AniList could not complete the request")
            val media = root.getJSONObject("data").getJSONObject("Page").getJSONArray("media")
            return buildList {
                for (index in 0 until media.length()) {
                    val item = media.getJSONObject(index)
                    val titleObject = item.optJSONObject("title")
                    val title = titleObject?.optString("english").orEmpty()
                        .ifBlank { titleObject?.optString("romaji").orEmpty() }
                    if (title.isBlank()) continue
                    val cover = item.optJSONObject("coverImage")?.optString("large")
                    val genresJson = item.optJSONArray("genres")
                    val genres = buildList {
                        if (genresJson != null) {
                            for (genreIndex in 0 until genresJson.length()) add(genresJson.optString(genreIndex))
                        }
                    }
                    add(
                        Anime(
                            id = item.optInt("id"),
                            title = title,
                            coverImage = cover?.takeIf { it.startsWith("https://") },
                            episodes = if (item.isNull("episodes")) null else item.optInt("episodes"),
                            score = if (item.isNull("averageScore")) null else item.optInt("averageScore"),
                            genres = genres,
                            description = item.optString("description").takeIf { it.isNotBlank() }
                        )
                    )
                }
            }
        } finally {
            connection.disconnect()
        }
    }
}
}{'
              id
              title { romaji english }
              coverImage { large }
              episodes
              averageScore
              genres
              description(asHtml: false)
            }
          }
        }
        """.trimIndent(),
        query
    )

    private suspend fun request(graphql: String, search: String? = null): List<Anime> {
        val connection = (URL(ENDPOINT).openConnection() as HttpURLConnection).apply {
            requestMethod = "POST"
            connectTimeout = 10_000
            readTimeout = 15_000
            doOutput = true
            setRequestProperty("Content-Type", "application/json")
            setRequestProperty("Accept", "application/json")
        }
        try {
            val body = JSONObject().put("query", graphql)
            if (search != null) body.put("variables", JSONObject().put("search", search))
            connection.outputStream.use { it.write(body.toString().toByteArray(Charsets.UTF_8)) }
            val code = connection.responseCode
            val stream = if (code in 200..299) connection.inputStream else connection.errorStream
            val response = stream.bufferedReader(Charsets.UTF_8).use { it.readText() }
            if (code !in 200..299) throw IllegalStateException("AniList returned HTTP $code")
            val root = JSONObject(response)
            if (root.has("errors")) throw IllegalStateException("AniList could not complete the request")
            val media = root.getJSONObject("data").getJSONObject("Page").getJSONArray("media")
            return buildList {
                for (index in 0 until media.length()) {
                    val item = media.getJSONObject(index)
                    val titleObject = item.optJSONObject("title")
                    val title = titleObject?.optString("english").orEmpty()
                        .ifBlank { titleObject?.optString("romaji").orEmpty() }
                    if (title.isBlank()) continue
                    val cover = item.optJSONObject("coverImage")?.optString("large")
                    val genresJson = item.optJSONArray("genres")
                    val genres = buildList {
                        if (genresJson != null) {
                            for (genreIndex in 0 until genresJson.length()) add(genresJson.optString(genreIndex))
                        }
                    }
                    add(
                        Anime(
                            id = item.optInt("id"),
                            title = title,
                            coverImage = cover?.takeIf { it.startsWith("https://") },
                            episodes = if (item.isNull("episodes")) null else item.optInt("episodes"),
                            score = if (item.isNull("averageScore")) null else item.optInt("averageScore"),
                            genres = genres,
                            description = item.optString("description").takeIf { it.isNotBlank() }
                        )
                    )
                }
            }
        } finally {
            connection.disconnect()
        }
    }
}
}{'
          Page(perPage: 20) {
            media(type: ANIME, search: $search, sort: SEARCH_MATCH, isAdult: false) {
              id
              title { romaji english }
              coverImage { large }
              episodes
              averageScore
              genres
              description(asHtml: false)
            }
          }
        }
        """.trimIndent(),
        query
    )

    private suspend fun request(graphql: String, search: String? = null): List<Anime> {
        val connection = (URL(ENDPOINT).openConnection() as HttpURLConnection).apply {
            requestMethod = "POST"
            connectTimeout = 10_000
            readTimeout = 15_000
            doOutput = true
            setRequestProperty("Content-Type", "application/json")
            setRequestProperty("Accept", "application/json")
        }
        try {
            val body = JSONObject().put("query", graphql)
            if (search != null) body.put("variables", JSONObject().put("search", search))
            connection.outputStream.use { it.write(body.toString().toByteArray(Charsets.UTF_8)) }
            val code = connection.responseCode
            val stream = if (code in 200..299) connection.inputStream else connection.errorStream
            val response = stream.bufferedReader(Charsets.UTF_8).use { it.readText() }
            if (code !in 200..299) throw IllegalStateException("AniList returned HTTP $code")
            val root = JSONObject(response)
            if (root.has("errors")) throw IllegalStateException("AniList could not complete the request")
            val media = root.getJSONObject("data").getJSONObject("Page").getJSONArray("media")
            return buildList {
                for (index in 0 until media.length()) {
                    val item = media.getJSONObject(index)
                    val titleObject = item.optJSONObject("title")
                    val title = titleObject?.optString("english").orEmpty()
                        .ifBlank { titleObject?.optString("romaji").orEmpty() }
                    if (title.isBlank()) continue
                    val cover = item.optJSONObject("coverImage")?.optString("large")
                    val genresJson = item.optJSONArray("genres")
                    val genres = buildList {
                        if (genresJson != null) {
                            for (genreIndex in 0 until genresJson.length()) add(genresJson.optString(genreIndex))
                        }
                    }
                    add(
                        Anime(
                            id = item.optInt("id"),
                            title = title,
                            coverImage = cover?.takeIf { it.startsWith("https://") },
                            episodes = if (item.isNull("episodes")) null else item.optInt("episodes"),
                            score = if (item.isNull("averageScore")) null else item.optInt("averageScore"),
                            genres = genres,
                            description = item.optString("description").takeIf { it.isNotBlank() }
                        )
                    )
                }
            }
        } finally {
            connection.disconnect()
        }
    }
}
}search: String) {
          Page(perPage: 20) {
            media(type: ANIME, search: $search, sort: SEARCH_MATCH, isAdult: false) {
              id
              title { romaji english }
              coverImage { large }
              episodes
              averageScore
              genres
              description(asHtml: false)
            }
          }
        }
        """.trimIndent(),
        query
    )

    private suspend fun request(graphql: String, search: String? = null): List<Anime> {
        val connection = (URL(ENDPOINT).openConnection() as HttpURLConnection).apply {
            requestMethod = "POST"
            connectTimeout = 10_000
            readTimeout = 15_000
            doOutput = true
            setRequestProperty("Content-Type", "application/json")
            setRequestProperty("Accept", "application/json")
        }
        try {
            val body = JSONObject().put("query", graphql)
            if (search != null) body.put("variables", JSONObject().put("search", search))
            connection.outputStream.use { it.write(body.toString().toByteArray(Charsets.UTF_8)) }
            val code = connection.responseCode
            val stream = if (code in 200..299) connection.inputStream else connection.errorStream
            val response = stream.bufferedReader(Charsets.UTF_8).use { it.readText() }
            if (code !in 200..299) throw IllegalStateException("AniList returned HTTP $code")
            val root = JSONObject(response)
            if (root.has("errors")) throw IllegalStateException("AniList could not complete the request")
            val media = root.getJSONObject("data").getJSONObject("Page").getJSONArray("media")
            return buildList {
                for (index in 0 until media.length()) {
                    val item = media.getJSONObject(index)
                    val titleObject = item.optJSONObject("title")
                    val title = titleObject?.optString("english").orEmpty()
                        .ifBlank { titleObject?.optString("romaji").orEmpty() }
                    if (title.isBlank()) continue
                    val cover = item.optJSONObject("coverImage")?.optString("large")
                    val genresJson = item.optJSONArray("genres")
                    val genres = buildList {
                        if (genresJson != null) {
                            for (genreIndex in 0 until genresJson.length()) add(genresJson.optString(genreIndex))
                        }
                    }
                    add(
                        Anime(
                            id = item.optInt("id"),
                            title = title,
                            coverImage = cover?.takeIf { it.startsWith("https://") },
                            episodes = if (item.isNull("episodes")) null else item.optInt("episodes"),
                            score = if (item.isNull("averageScore")) null else item.optInt("averageScore"),
                            genres = genres,
                            description = item.optString("description").takeIf { it.isNotBlank() }
                        )
                    )
                }
            }
        } finally {
            connection.disconnect()
        }
    }
}
}search, sort: SEARCH_MATCH, isAdult: false) {
              id
              title { romaji english }
              coverImage { large }
              episodes
              averageScore
              genres
              description(asHtml: false)
            }
          }
        }
        """.trimIndent(),
        query
    )

    private suspend fun request(graphql: String, search: String? = null): List<Anime> {
        val connection = (URL(ENDPOINT).openConnection() as HttpURLConnection).apply {
            requestMethod = "POST"
            connectTimeout = 10_000
            readTimeout = 15_000
            doOutput = true
            setRequestProperty("Content-Type", "application/json")
            setRequestProperty("Accept", "application/json")
        }
        try {
            val body = JSONObject().put("query", graphql)
            if (search != null) body.put("variables", JSONObject().put("search", search))
            connection.outputStream.use { it.write(body.toString().toByteArray(Charsets.UTF_8)) }
            val code = connection.responseCode
            val stream = if (code in 200..299) connection.inputStream else connection.errorStream
            val response = stream.bufferedReader(Charsets.UTF_8).use { it.readText() }
            if (code !in 200..299) throw IllegalStateException("AniList returned HTTP $code")
            val root = JSONObject(response)
            if (root.has("errors")) throw IllegalStateException("AniList could not complete the request")
            val media = root.getJSONObject("data").getJSONObject("Page").getJSONArray("media")
            return buildList {
                for (index in 0 until media.length()) {
                    val item = media.getJSONObject(index)
                    val titleObject = item.optJSONObject("title")
                    val title = titleObject?.optString("english").orEmpty()
                        .ifBlank { titleObject?.optString("romaji").orEmpty() }
                    if (title.isBlank()) continue
                    val cover = item.optJSONObject("coverImage")?.optString("large")
                    val genresJson = item.optJSONArray("genres")
                    val genres = buildList {
                        if (genresJson != null) {
                            for (genreIndex in 0 until genresJson.length()) add(genresJson.optString(genreIndex))
                        }
                    }
                    add(
                        Anime(
                            id = item.optInt("id"),
                            title = title,
                            coverImage = cover?.takeIf { it.startsWith("https://") },
                            episodes = if (item.isNull("episodes")) null else item.optInt("episodes"),
                            score = if (item.isNull("averageScore")) null else item.optInt("averageScore"),
                            genres = genres,
                            description = item.optString("description").takeIf { it.isNotBlank() }
                        )
                    )
                }
            }
        } finally {
            connection.disconnect()
        }
    }
}
}{'
          Page(perPage: 20) {
            media(type: ANIME, search: $search, sort: SEARCH_MATCH, isAdult: false) {
              id
              title { romaji english }
              coverImage { large }
              episodes
              averageScore
              genres
              description(asHtml: false)
            }
          }
        }
        """.trimIndent(),
        query
    )

    private suspend fun request(graphql: String, search: String? = null): List<Anime> {
        val connection = (URL(ENDPOINT).openConnection() as HttpURLConnection).apply {
            requestMethod = "POST"
            connectTimeout = 10_000
            readTimeout = 15_000
            doOutput = true
            setRequestProperty("Content-Type", "application/json")
            setRequestProperty("Accept", "application/json")
        }
        try {
            val body = JSONObject().put("query", graphql)
            if (search != null) body.put("variables", JSONObject().put("search", search))
            connection.outputStream.use { it.write(body.toString().toByteArray(Charsets.UTF_8)) }
            val code = connection.responseCode
            val stream = if (code in 200..299) connection.inputStream else connection.errorStream
            val response = stream.bufferedReader(Charsets.UTF_8).use { it.readText() }
            if (code !in 200..299) throw IllegalStateException("AniList returned HTTP $code")
            val root = JSONObject(response)
            if (root.has("errors")) throw IllegalStateException("AniList could not complete the request")
            val media = root.getJSONObject("data").getJSONObject("Page").getJSONArray("media")
            return buildList {
                for (index in 0 until media.length()) {
                    val item = media.getJSONObject(index)
                    val titleObject = item.optJSONObject("title")
                    val title = titleObject?.optString("english").orEmpty()
                        .ifBlank { titleObject?.optString("romaji").orEmpty() }
                    if (title.isBlank()) continue
                    val cover = item.optJSONObject("coverImage")?.optString("large")
                    val genresJson = item.optJSONArray("genres")
                    val genres = buildList {
                        if (genresJson != null) {
                            for (genreIndex in 0 until genresJson.length()) add(genresJson.optString(genreIndex))
                        }
                    }
                    add(
                        Anime(
                            id = item.optInt("id"),
                            title = title,
                            coverImage = cover?.takeIf { it.startsWith("https://") },
                            episodes = if (item.isNull("episodes")) null else item.optInt("episodes"),
                            score = if (item.isNull("averageScore")) null else item.optInt("averageScore"),
                            genres = genres,
                            description = item.optString("description").takeIf { it.isNotBlank() }
                        )
                    )
                }
            }
        } finally {
            connection.disconnect()
        }
    }
}
}search: String) {
          Page(perPage: 20) {
            media(type: ANIME, search: $search, sort: SEARCH_MATCH, isAdult: false) {
              id
              title { romaji english }
              coverImage { large }
              episodes
              averageScore
              genres
              description(asHtml: false)
            }
          }
        }
        """.trimIndent(),
        query
    )

    private suspend fun request(graphql: String, search: String? = null): List<Anime> {
        val connection = (URL(ENDPOINT).openConnection() as HttpURLConnection).apply {
            requestMethod = "POST"
            connectTimeout = 10_000
            readTimeout = 15_000
            doOutput = true
            setRequestProperty("Content-Type", "application/json")
            setRequestProperty("Accept", "application/json")
        }
        try {
            val body = JSONObject().put("query", graphql)
            if (search != null) body.put("variables", JSONObject().put("search", search))
            connection.outputStream.use { it.write(body.toString().toByteArray(Charsets.UTF_8)) }
            val code = connection.responseCode
            val stream = if (code in 200..299) connection.inputStream else connection.errorStream
            val response = stream.bufferedReader(Charsets.UTF_8).use { it.readText() }
            if (code !in 200..299) throw IllegalStateException("AniList returned HTTP $code")
            val root = JSONObject(response)
            if (root.has("errors")) throw IllegalStateException("AniList could not complete the request")
            val media = root.getJSONObject("data").getJSONObject("Page").getJSONArray("media")
            return buildList {
                for (index in 0 until media.length()) {
                    val item = media.getJSONObject(index)
                    val titleObject = item.optJSONObject("title")
                    val title = titleObject?.optString("english").orEmpty()
                        .ifBlank { titleObject?.optString("romaji").orEmpty() }
                    if (title.isBlank()) continue
                    val cover = item.optJSONObject("coverImage")?.optString("large")
                    val genresJson = item.optJSONArray("genres")
                    val genres = buildList {
                        if (genresJson != null) {
                            for (genreIndex in 0 until genresJson.length()) add(genresJson.optString(genreIndex))
                        }
                    }
                    add(
                        Anime(
                            id = item.optInt("id"),
                            title = title,
                            coverImage = cover?.takeIf { it.startsWith("https://") },
                            episodes = if (item.isNull("episodes")) null else item.optInt("episodes"),
                            score = if (item.isNull("averageScore")) null else item.optInt("averageScore"),
                            genres = genres,
                            description = item.optString("description").takeIf { it.isNotBlank() }
                        )
                    )
                }
            }
        } finally {
            connection.disconnect()
        }
    }
}

package com.lunapulse.app

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.os.Bundle
import android.util.LruCache
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.focusable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.lunapulse.app.data.Anime
import com.lunapulse.app.data.AniListRepository
import java.net.HttpURLConnection
import java.net.URL
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

private val Obsidian = Color(0xFF0B0D12)
private val CardSurface = Color(0xFF141821)
private val ElectricBlue = Color(0xFF00A8FF)
private val MutedText = Color(0xFF9AA4B2)

private object ArtworkCache {
    private val cache = object : LruCache<String, Bitmap>(12 * 1024 * 1024) {
        override fun sizeOf(key: String, value: Bitmap): Int = value.byteCount
    }

    fun get(url: String): Bitmap? = cache.get(url)
    fun put(url: String, bitmap: Bitmap) { cache.put(url, bitmap) }
}

private suspend fun loadArtwork(url: String): Bitmap? = withContext(Dispatchers.IO) {
    ArtworkCache.get(url)?.let { return@withContext it }
    runCatching {
        val connection = (URL(url).openConnection() as HttpURLConnection).apply {
            connectTimeout = 8_000
            readTimeout = 10_000
            setRequestProperty("User-Agent", "LunaPulse-Android/0.1")
        }
        try {
            if (connection.responseCode !in 200..299) return@runCatching null
            val bitmap = connection.inputStream.use { BitmapFactory.decodeStream(it) } ?: return@runCatching null
            ArtworkCache.put(url, bitmap)
            bitmap
        } finally {
            connection.disconnect()
        }
    }.getOrNull()
}

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent {
            MaterialTheme {
                Surface(Modifier.fillMaxSize(), color = Obsidian) { LunaPulseHome() }
            }
        }
    }
}

private enum class Destination(val label: String) {
    HOME("Home"), BROWSE("Browse"), MY_LIST("My List"), PROFILE("Profile")
}

@Composable
private fun LunaPulseHome() {
    var selectedDestination by remember { mutableIntStateOf(0) }
    var anime by remember { mutableStateOf<List<Anime>>(emptyList()) }
    var isLoading by remember { mutableStateOf(true) }
    var errorMessage by remember { mutableStateOf<String?>(null) }
    var searchText by remember { mutableStateOf("") }
    var selectedAnime by remember { mutableStateOf<Anime?>(null) }
    val scope = rememberCoroutineScope()

    LaunchedEffect(Unit) {
        runCatching { withContext(Dispatchers.IO) { AniListRepository.trending() } }
            .onSuccess { anime = it; errorMessage = null }
            .onFailure { errorMessage = "Couldn't load anime. Check your connection and try again." }
        isLoading = false
    }

    fun searchAnime() {
        val query = searchText.trim()
        if (query.isEmpty()) return
        scope.launch {
            isLoading = true
            errorMessage = null
            selectedAnime = null
            runCatching { withContext(Dispatchers.IO) { AniListRepository.search(query) } }
                .onSuccess { anime = it }
                .onFailure { errorMessage = "Search failed. Check your connection and try again." }
            isLoading = false
        }
    }

    BoxWithConstraints(
        modifier = Modifier.fillMaxSize().background(Obsidian)
            .windowInsetsPadding(WindowInsets.safeDrawing)
            .padding(horizontal = 24.dp, vertical = 20.dp)
    ) {
        if (maxWidth >= 840.dp) {
            Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(28.dp)) {
                NavigationRail(selectedDestination, { selectedDestination = it; selectedAnime = null }, Modifier.width(150.dp))
                MainContent(
                    destination = Destination.entries[selectedDestination], anime = anime,
                    isLoading = isLoading, errorMessage = errorMessage, searchText = searchText,
                    onSearchTextChange = { searchText = it }, onSearch = ::searchAnime,
                    onSelectAnime = { selectedAnime = it }, selectedAnime = selectedAnime,
                    modifier = Modifier.weight(1f)
                )
            }
        } else {
            Column(Modifier.fillMaxSize()) {
                Header()
                Spacer(Modifier.height(20.dp))
                MainContent(
                    destination = Destination.entries[selectedDestination], anime = anime,
                    isLoading = isLoading, errorMessage = errorMessage, searchText = searchText,
                    onSearchTextChange = { searchText = it }, onSearch = ::searchAnime,
                    onSelectAnime = { selectedAnime = it }, selectedAnime = selectedAnime,
                    modifier = Modifier.weight(1f)
                )
                Spacer(Modifier.height(16.dp))
                BottomNavigation(selectedDestination) { selectedDestination = it; selectedAnime = null }
            }
        }
    }
}

@Composable
private fun NavigationRail(selected: Int, onSelect: (Int) -> Unit, modifier: Modifier = Modifier) {
    Column(modifier.padding(top = 18.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Brand()
        Spacer(Modifier.height(30.dp))
        Destination.entries.forEachIndexed { index, destination ->
            NavigationItem(destination.label, selected == index, { onSelect(index) }, Modifier.weight(1f))
        }
    }
}

@Composable
private fun Header() {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween) {
        Brand()
        Text("Anime discovery", color = MutedText, fontSize = 14.sp)
    }
}

@Composable
private fun Brand() {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Text("◔", color = ElectricBlue, fontSize = 30.sp, fontWeight = FontWeight.Bold)
        Spacer(Modifier.width(8.dp))
        Text("LunaPulse", color = Color.White, fontSize = 22.sp, fontWeight = FontWeight.Bold)
    }
}

@Composable
private fun MainContent(
    destination: Destination,
    anime: List<Anime>,
    isLoading: Boolean,
    errorMessage: String?,
    searchText: String,
    onSearchTextChange: (String) -> Unit,
    onSearch: () -> Unit,
    onSelectAnime: (Anime) -> Unit,
    selectedAnime: Anime?,
    modifier: Modifier = Modifier
) {
    Column(modifier.fillMaxWidth().verticalScroll(rememberScrollState())) {
        if (selectedAnime != null) {
            AnimeDetails(selectedAnime)
            Text("Back to results by selecting Browse.", color = MutedText, fontSize = 13.sp)
            return@Column
        }

        Text(destination.label, color = Color.White, fontSize = 28.sp, fontWeight = FontWeight.Bold)
        Spacer(Modifier.height(18.dp))
        when (destination) {
            Destination.HOME -> {
                if (anime.isNotEmpty()) FeaturedPanel(anime.first(), onSelectAnime)
                else FeaturedPanel(null, onSelectAnime)
                Spacer(Modifier.height(22.dp))
                Text("Trending Anime", color = Color.White, fontSize = 20.sp, fontWeight = FontWeight.SemiBold)
                Spacer(Modifier.height(12.dp))
                AnimeStatus(isLoading, errorMessage, anime.isEmpty())
                AnimeRow(anime, onSelectAnime)
                Spacer(Modifier.height(22.dp))
                Text("Continue Watching", color = Color.White, fontSize = 20.sp, fontWeight = FontWeight.SemiBold)
                Text("Your watch progress will appear here when tracking is added.", color = MutedText, fontSize = 13.sp)
            }
            Destination.BROWSE -> {
                OutlinedTextField(
                    value = searchText, onValueChange = onSearchTextChange,
                    modifier = Modifier.fillMaxWidth(), label = { Text("Search anime") },
                    singleLine = true
                )
                Spacer(Modifier.height(10.dp))
                Button(onClick = onSearch, enabled = searchText.isNotBlank() && !isLoading) { Text("Search") }
                Spacer(Modifier.height(16.dp))
                AnimeStatus(isLoading, errorMessage, anime.isEmpty())
                AnimeRow(anime, onSelectAnime)
            }
            Destination.MY_LIST, Destination.PROFILE -> {
                Box(
                    modifier = Modifier.fillMaxWidth().heightIn(min = 240.dp)
                        .background(CardSurface, RoundedCornerShape(20.dp)).padding(24.dp),
                    contentAlignment = Alignment.Center
                ) { Text("${destination.label} is coming soon", color = MutedText, fontSize = 18.sp) }
            }
        }
    }
}

@Composable
private fun AnimeStatus(isLoading: Boolean, errorMessage: String?, isEmpty: Boolean) {
    if (isLoading) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            CircularProgressIndicator(color = ElectricBlue, modifier = Modifier.width(20.dp))
            Text("Loading anime…", color = MutedText, fontSize = 14.sp)
        }
    } else if (errorMessage != null) {
        Text(errorMessage, color = MutedText, fontSize = 14.sp)
    } else if (isEmpty) {
        Text("No anime found.", color = MutedText, fontSize = 14.sp)
    }
}

@Composable
private fun FeaturedPanel(featured: Anime?, onSelectAnime: (Anime) -> Unit) {
    Card(
        onClick = { featured?.let(onSelectAnime) },
        modifier = Modifier.fillMaxWidth(),
        shape = RoundedCornerShape(22.dp)
    ) {
        Row(
            Modifier.fillMaxWidth().background(CardSurface).padding(20.dp),
            horizontalArrangement = Arrangement.spacedBy(16.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            if (featured?.coverImage != null) Artwork(featured.coverImage, featured.title, Modifier.width(88.dp).height(124.dp))
            Column(Modifier.weight(1f)) {
                Text("FEATURED ANIME", color = ElectricBlue, fontSize = 12.sp, fontWeight = FontWeight.Bold)
                Spacer(Modifier.height(10.dp))
                Text(featured?.title ?: "Discover your next favorite anime", color = Color.White, fontSize = 22.sp, fontWeight = FontWeight.Bold)
                Spacer(Modifier.height(8.dp))
                Text(featured?.genres?.take(3)?.joinToString(" • ") ?: "Trending picks from AniList", color = MutedText, fontSize = 13.sp)
            }
        }
    }
}

@Composable
private fun AnimeRow(anime: List<Anime>, onSelectAnime: (Anime) -> Unit) {
    if (anime.isEmpty()) return
    Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
        anime.forEach { item ->
            Card(onClick = { onSelectAnime(item) }, modifier = Modifier.width(128.dp), shape = RoundedCornerShape(12.dp)) {
                Column(Modifier.background(CardSurface).padding(8.dp)) {
                    if (item.coverImage != null) Artwork(item.coverImage, item.title, Modifier.fillMaxWidth().height(150.dp))
                    else Box(Modifier.fillMaxWidth().height(150.dp).background(Obsidian), contentAlignment = Alignment.Center) {
                        Text("No artwork", color = MutedText, fontSize = 11.sp)
                    }
                    Spacer(Modifier.height(8.dp))
                    Text(item.title, color = Color.White, fontSize = 12.sp, fontWeight = FontWeight.SemiBold, maxLines = 2)
                    item.score?.let { Text("Score: $it%", color = MutedText, fontSize = 11.sp) }
                }
            }
        }
    }
}

@Composable
private fun Artwork(url: String, title: String, modifier: Modifier = Modifier) {
    var bitmap by remember(url) { mutableStateOf(ArtworkCache.get(url)) }
    LaunchedEffect(url) { if (bitmap == null) bitmap = loadArtwork(url) }
    if (bitmap != null) {
        Image(bitmap!!.asImageBitmap(), contentDescription = "$title cover", modifier = modifier)
    } else {
        Box(modifier.background(CardSurface), contentAlignment = Alignment.Center) {
            Text("Loading artwork", color = MutedText, fontSize = 10.sp)
        }
    }
}

@Composable
private fun AnimeDetails(anime: Anime) {
    Text(anime.title, color = Color.White, fontSize = 26.sp, fontWeight = FontWeight.Bold)
    Spacer(Modifier.height(16.dp))
    anime.coverImage?.let { Artwork(it, anime.title, Modifier.width(180.dp).height(250.dp)) }
    Spacer(Modifier.height(12.dp))
    Text(
        listOfNotNull(anime.episodes?.let { "$it episodes" }, anime.score?.let { "Score $it%" })
            .joinToString("  •  "),
        color = ElectricBlue, fontSize = 14.sp
    )
    Spacer(Modifier.height(8.dp))
    Text(anime.genres.joinToString(" • "), color = MutedText, fontSize = 13.sp)
    Spacer(Modifier.height(16.dp))
    Text(anime.description ?: "No description is available.", color = Color.White, fontSize = 14.sp)
}

@Composable
private fun NavigationItem(label: String, selected: Boolean, onClick: () -> Unit, modifier: Modifier = Modifier) {
    Surface(onClick = onClick, modifier = modifier.fillMaxWidth(), shape = RoundedCornerShape(12.dp),
        color = if (selected) Color(0xFF10283A) else Color.Transparent) {
        Text(label, Modifier.padding(horizontal = 14.dp, vertical = 12.dp),
            color = if (selected) ElectricBlue else MutedText,
            fontWeight = if (selected) FontWeight.Bold else FontWeight.Medium)
    }
}

@Composable
private fun BottomNavigation(selected: Int, onSelect: (Int) -> Unit) {
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
        Destination.entries.forEachIndexed { index, destination ->
            NavigationItem(destination.label, selected == index, { onSelect(index) }, Modifier.weight(1f))
        }
    }
}

package com.lunapulse.app

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.enableEdgeToEdge
import androidx.activity.compose.setContent
import androidx.compose.foundation.background
import androidx.compose.foundation.focusable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

private val Obsidian = Color(0xFF0B0D12)
private val CardSurface = Color(0xFF141821)
private val ElectricBlue = Color(0xFF00A8FF)
private val MutedText = Color(0xFF9AA4B2)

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
    BoxWithConstraints(
        modifier = Modifier.fillMaxSize().background(Obsidian)
            .windowInsetsPadding(WindowInsets.safeDrawing)
            .padding(horizontal = 24.dp, vertical = 20.dp)
    ) {
        if (maxWidth >= 840.dp) {
            Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(28.dp)) {
                NavigationRail(selectedDestination, { selectedDestination = it }, Modifier.width(150.dp))
                HomeContent(Destination.entries[selectedDestination], Modifier.weight(1f))
            }
        } else {
            Column(Modifier.fillMaxSize()) {
                Header()
                Spacer(Modifier.height(20.dp))
                HomeContent(Destination.entries[selectedDestination], Modifier.weight(1f))
                Spacer(Modifier.height(16.dp))
                BottomNavigation(selectedDestination) { selectedDestination = it }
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
            NavigationItem(destination.label, selected == index) { onSelect(index) }
        }
    }
}

@Composable
private fun Header() {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween) {
        Brand()
        Text("Search     Profile", color = MutedText, fontSize = 14.sp)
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
private fun HomeContent(destination: Destination, modifier: Modifier = Modifier) {
    Column(modifier.fillMaxWidth().verticalScroll(rememberScrollState())) {
        Text(destination.label, color = Color.White, fontSize = 28.sp, fontWeight = FontWeight.Bold)
        Spacer(Modifier.height(18.dp))
        if (destination == Destination.HOME) {
            FeaturedPanel()
            Spacer(Modifier.height(22.dp))
            Text("Trending Anime", color = Color.White, fontSize = 20.sp, fontWeight = FontWeight.SemiBold)
            Spacer(Modifier.height(12.dp))
            Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                repeat(5) { index -> PosterPlaceholder("Trending ${index + 1}", Modifier.width(120.dp)) }
            }
            Spacer(Modifier.height(22.dp))
            Text("Continue Watching", color = Color.White, fontSize = 20.sp, fontWeight = FontWeight.SemiBold)
            Spacer(Modifier.height(12.dp))
            Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                repeat(3) { index -> PosterPlaceholder("Continue ${index + 1}", Modifier.width(120.dp)) }
            }
        } else {
            Box(
                modifier = Modifier.fillMaxWidth().heightIn(min = 240.dp)
                    .background(CardSurface, RoundedCornerShape(20.dp)).padding(24.dp),
                contentAlignment = Alignment.Center
            ) { Text("$destination is being built", color = MutedText, fontSize = 18.sp) }
        }
    }
}

@Composable
private fun FeaturedPanel() {
    Column(Modifier.fillMaxWidth().background(CardSurface, RoundedCornerShape(22.dp)).padding(24.dp)) {
        Text("FEATURED ANIME", color = ElectricBlue, fontSize = 12.sp, fontWeight = FontWeight.Bold)
        Spacer(Modifier.height(10.dp))
        Text("Your next favorite anime", color = Color.White, fontSize = 26.sp, fontWeight = FontWeight.Bold)
        Spacer(Modifier.height(8.dp))
        Text("A rotating spotlight from trending and seasonal picks.", color = MutedText, fontSize = 14.sp)
        Spacer(Modifier.height(18.dp))
        Text("Explore anime  →", color = ElectricBlue, fontWeight = FontWeight.SemiBold)
    }
}

@Composable
private fun PosterPlaceholder(title: String, modifier: Modifier = Modifier) {
    Column(modifier) {
        Box(Modifier.fillMaxWidth().height(112.dp).background(CardSurface, RoundedCornerShape(12.dp)).focusable())
        Spacer(Modifier.height(8.dp))
        Text(title, color = MutedText, fontSize = 12.sp)
    }
}

@Composable
private fun NavigationItem(label: String, selected: Boolean, onClick: () -> Unit) {
    Surface(onClick = onClick, modifier = Modifier.fillMaxWidth(), shape = RoundedCornerShape(12.dp),
        color = if (selected) Color(0xFF10283A) else Color.Transparent) {
        Text(label, Modifier.padding(horizontal = 14.dp, vertical = 12.dp),
            color = if (selected) ElectricBlue else MutedText,
            fontWeight = if (selected) FontWeight.Bold else FontWeight.Medium)
    }
}

@Composable
private fun BottomNavigation(selected: Int, onSelect: (Int) -> Unit) {
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
        Destination.entries.forEachIndexed { index, destination ->
            NavigationItem(destination.label, selected == index) { onSelect(index) }
        }
    }
}

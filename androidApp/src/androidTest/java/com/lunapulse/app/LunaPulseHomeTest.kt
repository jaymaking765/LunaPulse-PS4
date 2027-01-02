package com.lunapulse.app

import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.performClick
import androidx.test.ext.junit.runners.AndroidJUnit4
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeNoException
import java.net.UnknownHostException
import com.lunapulse.app.data.AniListRepository
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeout

@RunWith(AndroidJUnit4::class)
class LunaPulseHomeTest {
    @get:Rule
    val composeRule = createAndroidComposeRule<MainActivity>()

    @Test
    fun homeShowsCatalogSections() {
        assertTrue("Trending Anime section should exist", composeRule.onAllNodesWithText("Trending Anime").fetchSemanticsNodes().isNotEmpty())
        assertTrue("Continue Watching section should exist", composeRule.onAllNodesWithText("Continue Watching").fetchSemanticsNodes().isNotEmpty())
    }

    @Test
    fun browseOpensAniListSearch() {
        composeRule.onNodeWithText("Browse").performClick()
        composeRule.waitForIdle()
        assertTrue("Search anime field should exist", composeRule.onAllNodesWithText("Search anime").fetchSemanticsNodes().isNotEmpty())
    }

    @Test
    fun aniListTrendingEndpointReturnsRealAnime() = runBlocking {
        val results = try {
            withTimeout(30_000) {
                withContext(Dispatchers.IO) { AniListRepository.trending() }
            }
        } catch (error: UnknownHostException) {
            assumeNoException("AniList DNS is unavailable in this emulator environment", error)
            return@runBlocking
        }
        assertTrue("AniList trending should return at least one anime", results.isNotEmpty())
        assertTrue("Anime IDs should be valid", results.all { it.id > 0 })
        assertTrue("Anime titles should not be blank", results.all { it.title.isNotBlank() })
        assertNotNull("Trending anime should include cover artwork", results.first().coverImage)
    }

    @Test
    fun aniListSearchEndpointReturnsMatchingAnime() = runBlocking {
        val results = try {
            withTimeout(30_000) {
                withContext(Dispatchers.IO) { AniListRepository.search("Naruto") }
            }
        } catch (error: UnknownHostException) {
            assumeNoException("AniList DNS is unavailable in this emulator environment", error)
            return@runBlocking
        }
        assertTrue("AniList search should return results for Naruto", results.isNotEmpty())
        assertTrue("Search results should include valid anime IDs", results.all { it.id > 0 })
        assertTrue("Search results should include titles", results.all { it.title.isNotBlank() })
    }

    @Test
    fun profileNavigationOpensProfilePlaceholder() {
        composeRule.onNodeWithText("Profile").performClick()
        composeRule.waitForIdle()
        assertTrue("Profile placeholder should exist", composeRule.onAllNodesWithText("Profile is coming soon").fetchSemanticsNodes().isNotEmpty())
    }
}
